#include "propertiespanel.h"
#include "angledial.h"
#include <QCheckBox>
#include "core/livegradient.h"
#include "core/filllayer.h"
#include "optionsbar.h"
#include "gradienteditor.h"

#include "scaledslider.h"
#include "core/smartobject.h"
#include "adjustdialogs.h"
#include "adjusticon.h"
#include "colorpicker.h"

#include "icons.h"
#include "session.h"

#include "core/frame.h"
#include "core/artboard.h"
#include "core/fileformat.h"
#include "core/geometry.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QStandardItemModel>
#include <QToolButton>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>

namespace {

// Le cadre de la section Transformer : les pixels du calque, ou pour un calque de forme le cadre de son tracé
// (PhotoCraft : bounds of the path), arrondi aux pixels qui le contiennent
img::Rect transformBox(const img::Layer& l)
{
    if (l.shape && l.vmask)
        if (const auto cb = l.vmask->path.controlBounds()) {
            const int x0 = static_cast<int>(std::floor((*cb)[0])), y0 = static_cast<int>(std::floor((*cb)[1]));
            const int x1 = static_cast<int>(std::ceil((*cb)[2])), y1 = static_cast<int>(std::ceil((*cb)[3]));
            return {x0, y0, std::max(1, x1 - x0), std::max(1, y1 - y0)};
        }
    return img::contentBounds(l);
}

QDoubleSpinBox* lengthField(const QString& name, double value, bool enabled = true)
{
    auto* f = new QDoubleSpinBox;
    f->setObjectName(name);
    f->setRange(-1e6, 1e6);
    f->setDecimals(0);
    f->setSuffix(QObject::tr(" px"));
    f->setKeyboardTracking(false);
    f->setValue(value);
    f->setEnabled(enabled);
    f->setButtonSymbols(QAbstractSpinBox::NoButtons);
    return f;
}

QComboBox* combo(const QStringList& items, int current, std::initializer_list<int> enabled)
{
    auto* c = new QComboBox;
    c->addItems(items);
    auto* model = qobject_cast<QStandardItemModel*>(c->model());
    for (int i = 0; i < items.size(); ++i)
        if (model && std::find(enabled.begin(), enabled.end(), i) == enabled.end()) model->item(i)->setEnabled(false);
    c->setCurrentIndex(current);
    return c;
}

} // namespace

PropertiesPanel::PropertiesPanel(CommandLookup commands, QWidget* parent) : QWidget(parent), commands_(std::move(commands))
{
    setObjectName(QStringLiteral("propertiesPanel"));
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    auto* head = new QHBoxLayout;
    head->setContentsMargins(8, 6, 8, 6);
    head->setSpacing(6);
    head->addWidget(icon_ = new QLabel);
    head->addWidget(kind_ = new QLabel, 1);
    kind_->setObjectName(QStringLiteral("propertiesKind"));
    QFont bold = kind_->font();
    bold.setBold(true);
    kind_->setFont(bold);
    v->addLayout(head);
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    body_ = new QWidget;
    scroll->setWidget(body_);
    v->addWidget(scroll, 1);
    new QVBoxLayout(body_);
    rebuild();
}

void PropertiesPanel::setSession(Session* s)
{
    session_ = s;
    rebuild();
}

void PropertiesPanel::refresh() { rebuild(); }

// Une transformation en cours (PhotoCraft) : L, H, X et Y se lisent sans se modifier
void PropertiesPanel::transformStateChanged()
{
    const img::Layer* l = session_ ? session_->doc().activeLayer() : nullptr;
    if (!l) return;
    for (const char* name : {"width", "height", "x", "y"})
        if (QDoubleSpinBox* f = field(QLatin1String(name))) f->setEnabled(!session_->isTransforming() && !l->positionLocked());
    if (auto* box = body_->findChild<QComboBox*>(QStringLiteral("propertiesSmartInterpolation")))
        box->parentWidget()->setEnabled(!session_->isTransforming() && img::canSetSmartInterpolation(*l));
}

void PropertiesPanel::setTransformBox(const std::optional<QRectF>& box)
{
    const bool was = std::exchange(transformBox_, box.has_value());
    if (!box) {
        if (was) rebuild();
        return;
    }
    const std::pair<const char*, double> values[] = {{"width", box->width()}, {"height", box->height()}, {"x", box->x()}, {"y", box->y()}};
    for (const auto& [name, value] : values)
        if (QDoubleSpinBox* f = field(QLatin1String(name))) {
            f->setValue(value);
            f->setEnabled(false);
        }
}

AdjustDialog* PropertiesPanel::adjustmentEditor() const { return editor_; }

QString PropertiesPanel::kind() const { return kind_->text(); }

QDoubleSpinBox* PropertiesPanel::field(const QString& name) const { return body_->findChild<QDoubleSpinBox*>(name); }

QVBoxLayout* PropertiesPanel::section(QVBoxLayout* v, const QString& title)
{
    auto* t = new QLabel(title);
    QFont f = t->font();
    f.setBold(true);
    t->setFont(f);
    v->addWidget(t);
    auto* inner = new QVBoxLayout;
    inner->setContentsMargins(4, 0, 0, 8);
    v->addLayout(inner);
    auto* line = new QFrame;
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Plain);
    line->setStyleSheet(QStringLiteral("color: palette(mid);"));
    v->addWidget(line);
    return inner;
}

// Un bouton d'icône qui suit la commande du menu (active, cochée) ; sans icône, un bouton texte
void PropertiesPanel::commandButton(QLayout* l, const char* id, const char* icon, const QString& label)
{
    QAction* a = commands_ ? commands_(QLatin1String(id)) : nullptr;
    if (!a) return;
    if (icon) {
        auto* b = new QToolButton;
        b->setDefaultAction(a);
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setAutoRaise(true);
        b->setToolButtonStyle(Qt::ToolButtonIconOnly);
        b->setObjectName(QLatin1String(id));
        l->addWidget(b);
        return;
    }
    auto* b = new QPushButton(label.isEmpty() ? a->text().remove(QLatin1Char('&')) : label);
    b->setObjectName(QLatin1String(id));
    b->setEnabled(a->isEnabled());
    connect(b, &QPushButton::clicked, a, &QAction::trigger);
    l->addWidget(b);
}

void PropertiesPanel::rebuild()
{
    if (rebuilding_) return;
    // Les commandes d'un calque de réglage restent tant que le calque a le réglage qu'elles y ont mis (leurs
    // propres états d'historique) ; sinon (Annuler, autre calque) elles sont refaites
    if (editor_ && session_ && session_ == editorSession_) {
        const img::Layer* l = session_->doc().activeLayer();
        if (l && l->adjustment && l->uid == editorUid_ && img::encodeAdjustment(*l->adjustment) == editor_->applied()) {
            kind_->setText(QString::fromStdString(l->name));
            updateAdjustmentRow();
            return;
        }
    }
    rebuilding_ = true;
    if (editor_) editor_->flush(); // un changement pas encore inscrit dans l'historique
    editor_ = nullptr;
    // Les champs sont refaits : le panneau suit le calque choisi et ses bornes
    // Les anciens champs partent plus tard (l'un d'eux peut être en train d'émettre) : ils quittent la scène tout de suite
    for (QWidget* c : body_->findChildren<QWidget*>(Qt::FindDirectChildrenOnly)) {
        c->setObjectName(QString());
        for (QObject* o : c->findChildren<QObject*>()) o->setObjectName(QString());
        c->hide();
    }
    QLayout* old = body_->layout();
    while (QLayoutItem* it = old->takeAt(0)) {
        if (it->widget()) it->widget()->deleteLater();
        if (QLayout* l = it->layout()) {
            std::function<void(QLayout*)> clear = [&clear](QLayout* lay) {
                while (QLayoutItem* sub = lay->takeAt(0)) {
                    if (sub->widget()) sub->widget()->deleteLater();
                    if (sub->layout()) clear(sub->layout());
                    delete sub;
                }
            };
            clear(l);
        }
        delete it;
    }
    auto* v = static_cast<QVBoxLayout*>(old);
    v->setContentsMargins(8, 4, 8, 8);
    Session* s = session_;
    const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
    QString kindText, iconName;
    if (!s) {
        kindText = tr("Aucune propriété");
    } else if (l && s->hasMask() && s->editingMask() && !l->adjustment &&
               !(l->fill && !l->shape && l->fill->kind == img::FillContent::Kind::Gradient)) { // un calque Dégradé : sa section (PhotoCraft)
        kindText = tr("Masques");
        iconName = QStringLiteral("square-dashed");
        maskBody(v);
    } else if (!l || l->background) {
        kindText = tr("Document");
        iconName = QStringLiteral("image");
        documentBody(v);
    } else if (l->artboard) {
        kindText = tr("Plan de travail");
        iconName = QStringLiteral("frame");
        artboardBody(v);
    } else {
        if (l->adjustment) kindText = QString::fromStdString(l->name), iconName = adjustmentIcon(l->adjustment->kind);
        else if (l->shape) kindText = tr("Calque de forme"), iconName = QStringLiteral("shapes");
        else if (l->fill) kindText = tr("Calque de remplissage"), iconName = QStringLiteral("paint-bucket");
        else if (l->frame) kindText = tr("Cadre"), iconName = QStringLiteral("image");
        else if (l->group) kindText = tr("Groupe"), iconName = QStringLiteral("folder");
        else if (l->text) kindText = tr("Calque de texte"), iconName = QStringLiteral("type");
        else if (l->smart) kindText = l->smart->linkedPath.empty() ? tr("Objet dynamique incorporé") : tr("Objet dynamique lié"), iconName = QStringLiteral("image");
        else kindText = tr("Calque de pixels"), iconName = QStringLiteral("image");
        layerBody(v);
    }
    kind_->setText(kindText);
    icon_->setPixmap(iconName.isEmpty() ? QPixmap() : icons::get(iconName).pixmap(16, 16));
    v->addStretch(1);
    rebuilding_ = false;
}

void PropertiesPanel::artboardBody(QVBoxLayout* v)
{
    using Background = img::Artboard::Background;
    const auto& layer = *session_->doc().activeLayer();
    const img::Artboard board = *layer.artboard;
    const auto r = board.rect;
    const bool movable = !session_->isTransforming() && !layer.positionLocked();
    const auto current = [this, uid = layer.uid] {
        const auto* l = session_ ? session_->doc().activeLayer() : nullptr;
        return !rebuilding_ && l && l->uid == uid && l->artboard && !session_->isTransforming();
    };
    auto* sec = section(v, tr("Plan de travail"));
    auto* sizes = new QComboBox;
    sizes->setObjectName(QStringLiteral("propertiesArtboardPreset"));
    sizes->setAccessibleName(tr("Taille"));
    sizes->addItem(tr("Personnalisé"));
    for (const auto& preset : img::artboardPresets()) {
        sizes->addItem(QString::fromUtf8(preset.name), QSize(preset.width, preset.height));
        if (preset.width == r.w && preset.height == r.h) sizes->setCurrentIndex(sizes->count() - 1);
    }
    sizes->setEnabled(movable);
    sec->addWidget(sizes);
    connect(sizes, &QComboBox::activated, this, [this, current, sizes, r](int i) {
        if (!current()) return;
        const QSize size = sizes->itemData(i).toSize();
        if (size.isEmpty()) {
            rebuild();
            return;
        }
        session_->setArtboardRect(session_->doc().active(), QRect(QPoint(r.x, r.y), size));
    });
    auto* grid = new QGridLayout;
    const QString labels[] = {tr("L"), tr("H"), tr("X"), tr("Y")};
    const QString fields[] = {QStringLiteral("artboardWidth"), QStringLiteral("artboardHeight"), QStringLiteral("artboardX"), QStringLiteral("artboardY")};
    const int values[] = {r.w, r.h, r.x, r.y};
    for (int i = 0; i < 4; ++i) {
        auto* f = lengthField(fields[i], values[i], movable);
        f->setAccessibleName(labels[i]);
        f->setRange(i < 2 ? 1 : -img::kMaxDocumentSide, img::kMaxDocumentSide);
        grid->addWidget(new QLabel(labels[i]), i / 2, i % 2 * 2);
        grid->addWidget(f, i / 2, i % 2 * 2 + 1);
        connect(f, &QDoubleSpinBox::editingFinished, this, [this, current, f, i] {
            if (!current() || f->objectName().isEmpty()) return;
            const auto& doc = session_->doc();
            const auto box = doc.activeLayer()->artboard->rect;
            QRect next(box.x, box.y, box.w, box.h);
            const int value = qRound(f->value());
            if (i == 0) next.setWidth(value);
            if (i == 1) next.setHeight(value);
            if (i == 2) next.moveLeft(value);
            if (i == 3) next.moveTop(value);
            const QRect canvas = session_->docRect().united(next);
            if (canvas.width() > img::kMaxDocumentSide || canvas.height() > img::kMaxDocumentSide) {
                rebuild();
                return;
            }
            session_->setArtboardRect(doc.active(), next, true);
        });
    }
    sec->addLayout(grid);

    auto* row = new QHBoxLayout;
    row->addWidget(new QLabel(tr("Fond")));
    auto* background = new QComboBox;
    background->setObjectName(QStringLiteral("propertiesArtboardBackground"));
    background->setAccessibleName(tr("Fond du plan de travail"));
    background->addItems({tr("Blanc"), tr("Noir"), tr("Transparent"), tr("Autre…")});
    background->setCurrentIndex(int(board.background));
    auto* color = new QToolButton;
    color->setObjectName(QStringLiteral("propertiesArtboardColor"));
    color->setToolTip(tr("Couleur du fond du plan de travail"));
    color->setIcon(artboardBackgroundIcon(board));
    row->addWidget(background, 1);
    row->addWidget(color);
    sec->addLayout(row);
    const auto choose = [this, current, board, box = QPointer<QComboBox>(background)](int i) {
        if (!current()) return;
        img::Artboard next = board;
        next.background = static_cast<Background>(i);
        if (next.background == Background::Custom) {
            const auto c = board.background == Background::Custom ? board.color : board.fill();
            const QColor start = c.a ? QColor(c.r, c.g, c.b) : QColor(Qt::white);
            const auto picked = ColorPickerDialog::getColor(start, this, tr("Sélecteur de couleurs (couleur du fond du plan de travail)"));
            if (!current()) return;
            if (!picked.isValid()) {
                if (box) box->setCurrentIndex(int(board.background));
                return;
            }
            next.color = toRgba8(picked);
        }
        // Les propriétés ciblent le seul plan actif, même avec plusieurs plans sélectionnés.
        session_->setArtboardBackground(next, session_->doc().active());
    };
    connect(background, &QComboBox::activated, this, choose);
    connect(color, &QToolButton::clicked, this, [choose] { choose(int(Background::Custom)); });
}

void PropertiesPanel::documentBody(QVBoxLayout* v)
{
    Session* s = session_;
    const img::Document& d = s->doc();
    {
        QVBoxLayout* sec = section(v, tr("Zone de travail"));
        auto* grid = new QGridLayout;
        auto* w = lengthField(QStringLiteral("canvasWidth"), d.width());
        auto* h = lengthField(QStringLiteral("canvasHeight"), d.height());
        w->setRange(1, 300000);
        h->setRange(1, 300000);
        grid->addWidget(new QLabel(tr("L")), 0, 0);
        grid->addWidget(w, 0, 1);
        grid->addWidget(new QLabel(tr("H")), 1, 0);
        grid->addWidget(h, 1, 1);
        // X et Y : grisés sans plan de travail, comme dans Photoshop
        grid->addWidget(new QLabel(tr("X")), 0, 2);
        grid->addWidget(lengthField(QStringLiteral("canvasX"), 0, false), 0, 3);
        grid->addWidget(new QLabel(tr("Y")), 1, 2);
        grid->addWidget(lengthField(QStringLiteral("canvasY"), 0, false), 1, 3);
        sec->addLayout(grid);
        const auto resize = [this](int nw, int nh) {
            if (!session_) return;
            const img::Document& doc = session_->doc();
            if (nw == doc.width() && nh == doc.height()) return;
            // Ancrée au centre (règle de PhotoCraft)
            emit canvasSizeRequested(QRect(-(nw - doc.width()) / 2, -(nh - doc.height()) / 2, nw, nh));
        };
        connect(w, &QDoubleSpinBox::editingFinished, this, [resize, w, h] { resize(static_cast<int>(w->value()), static_cast<int>(h->value())); });
        connect(h, &QDoubleSpinBox::editingFinished, this, [resize, w, h] { resize(static_cast<int>(w->value()), static_cast<int>(h->value())); });
        // Orientation : Portrait et Paysage échangent la largeur et la hauteur
        auto* row = new QHBoxLayout;
        const bool portrait = d.height() > d.width(), square = d.width() == d.height();
        for (int k = 0; k < 2; ++k) {
            auto* b = new QToolButton;
            b->setObjectName(k == 0 ? QStringLiteral("canvasPortrait") : QStringLiteral("canvasLandscape"));
            b->setIcon(icons::get(k == 0 ? QStringLiteral("rectangle-vertical") : QStringLiteral("rectangle-horizontal")));
            b->setToolTip(k == 0 ? tr("Portrait") : tr("Paysage"));
            b->setCheckable(true);
            b->setChecked(k == 0 ? portrait : !portrait);
            b->setAutoRaise(true);
            const bool change = k == 0 ? !portrait && !square : portrait;
            connect(b, &QToolButton::clicked, this, [resize, change, this] {
                if (change && session_) resize(session_->doc().height(), session_->doc().width());
                else rebuild();
            });
            row->addWidget(b);
        }
        row->addStretch(1);
        sec->addLayout(row);
        sec->addWidget(new QLabel(tr("Résolution : %1 pixels/pouce").arg(QLocale().toString(d.resolution, 'g', 6))));
        auto* form = new QGridLayout;
        form->addWidget(new QLabel(tr("Mode")), 0, 0);
        // Les deux listes lancent les commandes d'Image › Mode, grisées comme elles
        const auto commandCombo = [&](const QStringList& names, const QStringList& ids, int current) {
            QComboBox* c = combo(names, current, {});
            auto* model = qobject_cast<QStandardItemModel*>(c->model());
            for (int i = 0; i < ids.size(); ++i)
                if (const QAction* a = commands_ ? commands_(QStringLiteral("image.mode.") + ids[i]) : nullptr; a && a->isEnabled()) model->item(i)->setEnabled(true);
            connect(c, &QComboBox::activated, this, [this, ids, current](int i) {
                if (i == current) return;
                QTimer::singleShot(0, this, [this, id = ids[i]] { // la commande reconstruit le panneau : pas pendant le signal
                    if (QAction* a = commands_(QStringLiteral("image.mode.") + id)) a->trigger();
                    refresh();
                });
            });
            return c;
        };
        constexpr img::ColorMode kModes[] = {img::ColorMode::Bitmap, img::ColorMode::Grayscale, img::ColorMode::Duotone, img::ColorMode::Indexed, img::ColorMode::Rgb, img::ColorMode::Cmyk, img::ColorMode::Lab, img::ColorMode::Multichannel};
        const img::PixelFormat format = d.color.format;
        QComboBox* mode = commandCombo({tr("Bitmap"), tr("Niveaux de gris"), tr("Bichromie"), tr("Couleurs indexées"), tr("Couleurs RVB"), tr("Couleurs CMJN"), tr("Couleurs Lab"), tr("Multicouche")},
                                       {QStringLiteral("bitmap"), QStringLiteral("grayscale"), QStringLiteral("duotone"), QStringLiteral("indexedColor"), QStringLiteral("rgb"), QStringLiteral("cmyk"), QStringLiteral("lab"), QStringLiteral("multichannel")},
                                       static_cast<int>(std::find(std::begin(kModes), std::end(kModes), format.mode) - std::begin(kModes)));
        mode->setObjectName(QStringLiteral("docMode"));
        form->addWidget(mode, 0, 1);
        form->addWidget(new QLabel(tr("Profondeur")), 1, 0);
        QComboBox* depth = commandCombo({tr("8 bits/couche"), tr("16 bits/couche"), tr("32 bits/couche")}, {QStringLiteral("bits8"), QStringLiteral("bits16"), QStringLiteral("bits32")}, static_cast<int>(format.sample));
        depth->setObjectName(QStringLiteral("docDepth"));
        form->addWidget(depth, 1, 1);
        form->addWidget(new QLabel(tr("Remplissage")), 2, 0);
        QComboBox* fill = combo({tr("Couleur d'arrière-plan")}, 0, {0});
        fill->setEnabled(false);
        form->addWidget(fill, 2, 1);
        sec->addLayout(form);
    }
    {
        QVBoxLayout* sec = section(v, tr("Règles et grilles"));
        auto* row = new QHBoxLayout;
        commandButton(row, "view.rulers", "ruler");
        commandButton(row, "view.show.grid", "grid-2x2");
        commandButton(row, "view.show.pixelGrid", "grid-3x3");
        row->addStretch(1);
        sec->addLayout(row);
    }
    {
        QVBoxLayout* sec = section(v, tr("Repères"));
        auto* row = new QHBoxLayout;
        commandButton(row, "view.show.guides", "layout-grid");
        commandButton(row, "view.lockGuides", "lock");
        commandButton(row, "view.newGuide", "plus");
        commandButton(row, "view.clearGuides", "trash-2");
        row->addStretch(1);
        sec->addLayout(row);
    }
}

void PropertiesPanel::applyTransform(double nw, double nh, bool widthTyped)
{
    Session* s = session_;
    if (!s || s->isTransforming()) return;
    const img::Layer* l = s->doc().activeLayer();
    if (!l) return;
    const img::Rect b = transformBox(*l);
    if (b.empty()) return;
    nw = std::max(1.0, nw);
    nh = std::max(1.0, nh);
    if (linked_) {
        if (widthTyped) nh = std::max(1.0, nw * b.h / b.w);
        else nw = std::max(1.0, nh * b.w / b.h);
    }
    if (std::abs(nw - b.w) < 0.5 && std::abs(nh - b.h) < 0.5) return;
    // Mise à l'échelle depuis le coin haut gauche du contenu ; tout le calque, même avec une sélection
    const img::Mask keep = s->doc().selection();
    if (!keep.empty()) s->doc().setSelection(img::Mask{});
    if (!s->beginTransform()) {
        if (!keep.empty()) s->doc().setSelection(keep);
        return;
    }
    const double sx = nw / b.w, sy = nh / b.h;
    const img::Affine m{sx, 0, 0, sy, b.x - sx * b.x, b.y - sy * b.y};
    s->endTransform(&m, img::Resample::Bicubic, tr("Transformation"));
    if (!keep.empty()) {
        s->doc().setSelection(keep);
        s->amendLast();
    }
}

// Calque de réglage, comme dans Photoshop : ses commandes, puis la rangée du bas (écrêter, état précédent,
// valeurs par défaut, visibilité, supprimer ; règles de PhotoCraft, panels/adjustment_bottom_row.rs)
void PropertiesPanel::adjustmentBody(QVBoxLayout* v, int index)
{
    Session* s = session_;
    const img::Layer& l = s->doc().layer(index);
    if (!start_ || start_->first != l.uid) start_ = std::make_pair(l.uid, *l.adjustment);
    auto* host = new QWidget;
    host->setObjectName(QStringLiteral("adjustmentHost"));
    auto* hl = new QVBoxLayout(host);
    hl->setContentsMargins(0, 0, 0, 0);
    v->addWidget(host);
    if (adjustmentEditor_) adjustmentEditor_(host, index);
    editor_ = host->findChild<AdjustDialog*>();
    editorSession_ = s;
    editorUid_ = l.uid;
    if (!editor_) {
        auto* none = new QLabel(tr("Ce réglage n'a pas de paramètres."));
        none->setEnabled(false);
        hl->addWidget(none);
    }
    auto* row = new QHBoxLayout;
    row->setSpacing(2);
    const auto button = [&](const char* name, const char* icon, const QString& tip) {
        auto* b = new QToolButton;
        b->setObjectName(QLatin1String(name));
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setAutoRaise(true);
        b->setToolTip(tip);
        row->addWidget(b);
        return b;
    };
    clipButton_ = button("adjustClip", "corner-right-down", QString()); // flèche coudée du panneau Calques
    clipButton_->setCheckable(true);
    connect(clipButton_, &QToolButton::clicked, this, [this] {
        if (session_) session_->toggleClipping();
    });
    previousButton_ = button("adjustPrevious", "undo-2", tr("Maintenir pour afficher l'état précédent"));
    // Maintenu : le réglage qu'avait le calque quand le panneau l'a montré
    connect(previousButton_, &QToolButton::pressed, this, [this] {
        const int i = session_ ? session_->doc().active() : -1;
        if (i < 0 || !start_ || !session_->doc().layer(i).adjustment) return;
        if (editor_) editor_->flush();
        held_ = *session_->doc().layer(i).adjustment;
        session_->setLayerAdjustment(i, start_->second);
    });
    connect(previousButton_, &QToolButton::released, this, [this] {
        const int i = session_ ? session_->doc().active() : -1;
        if (i < 0 || !session_->doc().layer(i).adjustment) return;
        if (!held_) return;
        session_->setLayerAdjustment(i, *held_); // le réglage d'avant l'appui
        held_.reset();
    });
    resetButton_ = button("adjustReset", "rotate-ccw", tr("Rétablir les valeurs par défaut du réglage"));
    connect(resetButton_, &QToolButton::clicked, this, [this] {
        const int i = session_ ? session_->doc().active() : -1;
        if (i < 0 || !session_->doc().layer(i).adjustment) return;
        if (editor_) editor_->flush();
        const img::Adjustment& now = *session_->doc().layer(i).adjustment;
        img::Adjustment def{.kind = now.kind};
        if (now.kind == img::Adjustment::Kind::GradientMap) def.gradientStops = now.gradientStops;
        if (img::encodeAdjustment(def) == img::encodeAdjustment(now)) return;
        const QString title = editor_ ? editor_->windowTitle() : QString::fromStdString(session_->doc().layer(i).name);
        session_->setLayerAdjustment(i, def);
        session_->commit(tr("Modifier le calque %1").arg(title)); // l'historique refait les commandes
    });
    eyeButton_ = button("adjustVisible", "eye", tr("Activer/Désactiver la visibilité du calque"));
    connect(eyeButton_, &QToolButton::clicked, this, [this] {
        const int i = session_ ? session_->doc().active() : -1;
        if (i >= 0) session_->setLayerVisible(i, !session_->doc().layer(i).visible);
    });
    row->addStretch(1);
    QToolButton* del = button("adjustDelete", "trash-2", tr("Supprimer ce calque de réglage"));
    connect(del, &QToolButton::clicked, this, [this] {
        if (QAction* a = commands_ ? commands_(QStringLiteral("layer.delete")) : nullptr) a->trigger();
    });
    v->addLayout(row);
    updateAdjustmentRow();
}

void PropertiesPanel::updateAdjustmentRow()
{
    const img::Layer* l = session_ ? session_->doc().activeLayer() : nullptr;
    if (!l || !clipButton_) return;
    clipButton_->setChecked(l->clipped);
    // Textes de PhotoCraft (panels/adjustment_bottom_row.rs)
    clipButton_->setToolTip(l->clipped ? tr("Modifie seulement le calque du dessous. Cliquer pour modifier tous les calques du dessous.")
                                       : tr("Modifie tous les calques du dessous. Cliquer pour ne modifier que le calque du dessous."));
    const bool changed = start_ && l->adjustment && start_->first == l->uid && img::encodeAdjustment(*l->adjustment) != img::encodeAdjustment(start_->second);
    if (!previousButton_->isDown()) previousButton_->setEnabled(changed);
    resetButton_->setEnabled(l->adjustment && img::encodeAdjustment(*l->adjustment) != img::encodeAdjustment(img::Adjustment{.kind = l->adjustment->kind}));
    eyeButton_->setIcon(icons::get(l->visible ? QStringLiteral("eye") : QStringLiteral("eye-off")));
}

void PropertiesPanel::layerBody(QVBoxLayout* v)
{
    Session* s = session_;
    const img::Document& d = s->doc();
    const int index = d.active();
    const img::Layer& l = d.layer(index);
    if (l.adjustment) {
        adjustmentBody(v, index);
        return;
    }
    if (l.fill && !l.shape && l.fill->kind == img::FillContent::Kind::Gradient) gradientSection(v, index);
    if (l.fill && !l.shape) {
        QVBoxLayout* sec = section(v, tr("Remplissage"));
        auto* edit = new QPushButton(tr("Modifier le remplissage..."));
        edit->setObjectName(QStringLiteral("propertiesEditAdjustment"));
        connect(edit, &QPushButton::clicked, this, [this, index] { emit editAdjustmentRequested(index); });
        sec->addWidget(edit);
    }
    if (l.smart) {
        // Objet dynamique : le fichier du contenu (le chemin d'un objet lié), comme dans Photoshop
        QVBoxLayout* sec = section(v, tr("Contenu"));
        auto* file = new QLabel(QString::fromStdString(l.smart->linkedPath.empty() ? l.smart->fileName : l.smart->linkedPath));
        file->setObjectName(QStringLiteral("propertiesSmartFile"));
        file->setWordWrap(true);
        sec->addWidget(file);

        auto* row = new QWidget;
        auto* form = new QFormLayout(row);
        form->setContentsMargins(0, 0, 0, 0);
        auto* method = new QComboBox;
        method->setObjectName(QStringLiteral("propertiesSmartInterpolation"));
        method->addItem(tr("Au plus proche"), static_cast<int>(img::Resample::Nearest));
        method->addItem(tr("Bilinéaire"), static_cast<int>(img::Resample::Bilinear));
        method->addItem(tr("Bicubique"), static_cast<int>(img::Resample::Bicubic));
        // Sans choix enregistré, Bicubique est le rendu par défaut, mais le choisir crée bien un état.
        method->setPlaceholderText(tr("Bicubique"));
        method->setCurrentIndex(l.smart->method ? method->findData(static_cast<int>(*l.smart->method)) : -1);
        form->addRow(tr("Interpolation :"), method);
        row->setEnabled(!s->isTransforming() && img::canSetSmartInterpolation(l));
        section(v, tr("Objet dynamique"))->addWidget(row);
        connect(method, &QComboBox::activated, this, [this, method](int i) {
            if (i < 0 || !method->isEnabled()) return;
            // En masquant l'ancienne liste, Qt enverrait le focus et le défilement aux actions rapides.
            method->clearFocus();
            emit smartInterpolationRequested(static_cast<img::Resample>(method->itemData(i).toInt()));
        });
    }
    if (const int frame = img::frameOf(d, index); frame >= 0) frameSection(v, frame);
    // Transformer : L et H (liés), X et Y, en pixels
    const img::Rect b = transformBox(l);
    if (!l.adjustment && !b.empty()) {
        QVBoxLayout* sec = section(v, tr("Transformer"));
        auto* grid = new QGridLayout;
        auto* w = lengthField(QStringLiteral("width"), b.w);
        auto* h = lengthField(QStringLiteral("height"), b.h);
        auto* x = lengthField(QStringLiteral("x"), b.x);
        auto* y = lengthField(QStringLiteral("y"), b.y);
        w->setRange(1, 1e6);
        h->setRange(1, 1e6);
        auto* link = new QToolButton;
        link->setObjectName(QStringLiteral("transformLink"));
        link->setIcon(icons::get(QStringLiteral("link")));
        link->setToolTip(tr("Conserver les proportions"));
        link->setCheckable(true);
        link->setChecked(linked_);
        link->setAutoRaise(true);
        connect(link, &QToolButton::toggled, this, [this](bool on) { linked_ = on; });
        grid->addWidget(new QLabel(tr("L")), 0, 0);
        grid->addWidget(w, 0, 1);
        grid->addWidget(link, 0, 2, 2, 1);
        grid->addWidget(new QLabel(tr("H")), 1, 0);
        grid->addWidget(h, 1, 1);
        grid->addWidget(new QLabel(tr("X")), 0, 3);
        grid->addWidget(x, 0, 4);
        grid->addWidget(new QLabel(tr("Y")), 1, 3);
        grid->addWidget(y, 1, 4);
        sec->addLayout(grid);
        const bool locked = l.positionLocked() || session_->isTransforming();
        for (QDoubleSpinBox* f : {w, h, x, y}) f->setEnabled(!locked);
        const img::LiveShape* live = l.shape && l.vmask ? img::liveShape(*l.vmask) : nullptr;
        if (const auto line = live ? img::lineFrameSize(*live) : std::nullopt) {
            // Trait dynamique (PhotoCraft #13265) : L sa longueur, H son épaisseur, à deux décimales et sans lien ;
            // l'angle, en lecture seule, puis Symétrie axe horizontal et axe vertical
            for (QDoubleSpinBox* f : {w, h}) {
                f->setDecimals(2);
                f->setRange(0.01, 1e6);
            }
            {
                const QSignalBlocker bw(w), bh(h);
                w->setValue(line->first);
                h->setValue(line->second);
            }
            link->setChecked(false);
            link->setEnabled(false);
            auto* angle = new QDoubleSpinBox;
            angle->setObjectName(QStringLiteral("transformAngle"));
            angle->setRange(-180, 180);
            angle->setDecimals(2);
            angle->setSuffix(QStringLiteral(" °"));
            angle->setReadOnly(true);
            angle->setButtonSymbols(QAbstractSpinBox::NoButtons);
            angle->setValue(img::lineAngle(*live));
            angle->setToolTip(tr("Angle"));
            grid->addWidget(new QLabel(tr("Angle")), 2, 0);
            grid->addWidget(angle, 2, 1);
            auto* flips = new QHBoxLayout;
            // Les actions du menu Édition retournent toute la sélection. Ces boutons désignent le trait affiché.
            const bool canFlip = s->canFlipLine();
            const auto addFlip = [&](img::Turn turn, const QString& id, const QString& icon, const QString& label) {
                auto* button = new QToolButton;
                button->setObjectName(id);
                button->setAutoRaise(true);
                button->setIcon(icons::get(icon));
                button->setToolTip(label);
                button->setAccessibleName(label);
                button->setEnabled(canFlip);
                connect(button, &QToolButton::clicked, this, [this, uid = l.uid, turn] {
                    if (session_ && session_->doc().activeLayer() && session_->doc().activeLayer()->uid == uid) session_->flipLine(turn);
                });
                flips->addWidget(button);
            };
            addFlip(img::Turn::FlipHorizontal, QStringLiteral("edit.transform.flipHorizontal"), QStringLiteral("flip-horizontal-2"), tr("Symétrie axe horizontal"));
            addFlip(img::Turn::FlipVertical, QStringLiteral("edit.transform.flipVertical"), QStringLiteral("flip-vertical-2"), tr("Symétrie axe vertical"));
            flips->addStretch(1);
            grid->addLayout(flips, 2, 3, 1, 2);
            const int index = d.active();
            const auto resize = [this, w, h, index] {
                if (Session* ss = session_; ss && index < ss->doc().layerCount()) ss->resizeLine(index, w->value(), h->value());
            };
            connect(w, &QDoubleSpinBox::editingFinished, this, resize);
            connect(h, &QDoubleSpinBox::editingFinished, this, resize);
        } else {
            connect(w, &QDoubleSpinBox::editingFinished, this, [this, w, h] { applyTransform(w->value(), h->value(), true); });
            connect(h, &QDoubleSpinBox::editingFinished, this, [this, w, h] { applyTransform(w->value(), h->value(), false); });
        }
        const auto move = [this, x, y] {
            Session* ss = session_;
            if (!ss || ss->isTransforming() || !ss->doc().activeLayer()) return;
            const img::Rect now = transformBox(*ss->doc().activeLayer());
            const int dx = static_cast<int>(std::lround(x->value())) - now.x, dy = static_cast<int>(std::lround(y->value())) - now.y;
            if (dx == 0 && dy == 0) return;
            ss->moveActiveLayerBy(dx, dy);
            ss->commit(tr("Déplacer"));
        };
        connect(x, &QDoubleSpinBox::editingFinished, this, move);
        connect(y, &QDoubleSpinBox::editingFinished, this, move);
    }
    if (l.shape && l.fill) shapeAppearance(v, index);
    if (l.shape && l.vmask && img::liveShape(*l.vmask)) liveShapeSection(v, index);
    vectorMaskSection(v);
    // Aligner et répartir
    {
        QVBoxLayout* sec = section(v, tr("Aligner et répartir"));
        const char* keys[6] = {"topEdges", "verticalCenters", "bottomEdges", "leftEdges", "horizontalCenters", "rightEdges"};
        const char* alignIcons[6] = {"align-start-horizontal", "align-center-horizontal", "align-end-horizontal",
                                     "align-start-vertical",   "align-center-vertical",   "align-end-vertical"};
        const char* distIcons[6] = {"align-vertical-distribute-start",   "align-vertical-distribute-center",   "align-vertical-distribute-end",
                                    "align-horizontal-distribute-start", "align-horizontal-distribute-center", "align-horizontal-distribute-end"};
        auto* row = new QHBoxLayout;
        for (int i = 0; i < 6; ++i) commandButton(row, (QByteArray("layer.align.") + keys[i]).constData(), alignIcons[i]);
        row->addStretch(1);
        sec->addLayout(row);
        auto* row2 = new QHBoxLayout;
        for (int i = 0; i < 6; ++i) commandButton(row2, (QByteArray("layer.distribute.") + keys[i]).constData(), distIcons[i]);
        row2->addStretch(1);
        sec->addLayout(row2);
    }
    // Actions rapides du genre de calque (seulement celles qui sont actives, comme PhotoCraft), libellés de Photoshop
    struct Quick {
        const char* id;
        const char* label;
    };
    std::vector<Quick> actions;
    if (l.text)
        actions = {{"type.convertToShape", QT_TR_NOOP("Convertir en forme")},
                   {"type.convertToParagraphText", QT_TR_NOOP("Convertir en texte de paragraphe")},
                   {"type.convertToPointText", QT_TR_NOOP("Convertir en texte de point")},
                   {"type.warpText", QT_TR_NOOP("Créer un texte déformé")},
                   {"type.rasterizeTypeLayer", QT_TR_NOOP("Pixelliser le texte")}};
    else if (l.smart)
        actions = {{"layer.smartObjects.editContents", QT_TR_NOOP("Modifier le contenu")},
                   {"layer.smartObjects.convertToLayers", QT_TR_NOOP("Convertir en calques")},
                   {"layer.rasterize.smartObject", QT_TR_NOOP("Pixelliser l'objet dynamique")}};
    else if (l.shape)
        actions = {{"layer.rasterize.shape", QT_TR_NOOP("Pixelliser la forme")},
                   {"layer.smartObjects.convertToSmartObject", QT_TR_NOOP("Convertir en objet dynamique")},
                   {"shape.roundCorners", QT_TR_NOOP("Arrondir les angles…")}};
    else if (l.group)
        actions = {{"layer.ungroupLayers", QT_TR_NOOP("Dissocier les calques")},
                   {"layer.smartObjects.convertToSmartObject", QT_TR_NOOP("Convertir en objet dynamique")}};
    else if (l.fill) actions = {{"layer.rasterize.fillContent", QT_TR_NOOP("Pixelliser le contenu de remplissage")}};
    else actions = {{"layer.removeBackground", QT_TR_NOOP("Supprimer l'arrière-plan")}, {"select.subject", QT_TR_NOOP("Sélectionner le sujet")}};
    std::vector<Quick> live;
    for (const Quick& q : actions)
        if (QAction* a = commands_ ? commands_(QLatin1String(q.id)) : nullptr; a && a->isEnabled()) live.push_back(q);
    if (!live.empty()) {
        QVBoxLayout* sec = section(v, tr("Actions rapides"));
        auto* grid = new QGridLayout;
        int n = 0;
        for (const Quick& q : live) {
            auto* holder = new QHBoxLayout;
            commandButton(holder, q.id, nullptr, tr(q.label));
            grid->addLayout(holder, n / 2, n % 2);
            ++n;
        }
        sec->addLayout(grid);
    }
}

void PropertiesPanel::frameSection(QVBoxLayout* v, int frame)
{
    const img::Document& d = session_->doc();
    const auto cb = d.layer(frame).vmask ? d.layer(frame).vmask->path.controlBounds() : std::nullopt;
    if (!cb) return;
    const bool locked = img::frameLocked(d, frame), filled = img::frameContent(d, frame) >= 0;
    QVBoxLayout* sec = section(v, tr("Cadre"));
    auto* target = new QComboBox;
    target->setObjectName(QStringLiteral("frameTarget"));
    target->setAccessibleName(tr("Cible du cadre"));
    target->addItem(tr("Cadre"));
    if (filled) target->addItems({tr("Image"), tr("Les deux")});
    target->setCurrentIndex(int(session_->frameTarget(frame)));
    target->setEnabled(filled && !locked);
    connect(target, &QComboBox::activated, this, [this, frame](int n) {
        session_->selectFrame(frame, Session::FrameTarget(n));
    });
    sec->addWidget(target);
    auto* grid = new QGridLayout;
    QDoubleSpinBox* f[4] = {lengthField(QStringLiteral("frameWidth"), (*cb)[2] - (*cb)[0], !locked), lengthField(QStringLiteral("frameHeight"), (*cb)[3] - (*cb)[1], !locked),
                            lengthField(QStringLiteral("frameX"), (*cb)[0], !locked), lengthField(QStringLiteral("frameY"), (*cb)[1], !locked)};
    const QString names[4] = {tr("L"), tr("H"), tr("X"), tr("Y")};
    f[0]->setMinimum(1);
    f[1]->setMinimum(1);
    for (int i = 0; i < 4; ++i) {
        grid->addWidget(new QLabel(names[i]), i / 2, i % 2 * 2);
        grid->addWidget(f[i], i / 2, i % 2 * 2 + 1);
        connect(f[i], &QDoubleSpinBox::valueChanged, this, [this, frame, i](double value) {
            const img::Document& doc = session_->doc();
            if (rebuilding_ || frame >= doc.layerCount() || !doc.layer(frame).frame) return;
            std::array<double, 4> r = *doc.layer(frame).vmask->path.controlBounds();
            if (i < 2) r[static_cast<size_t>(i) + 2] = r[static_cast<size_t>(i)] + value;
            else {
                const size_t k = static_cast<size_t>(i) - 2;
                r[k + 2] += value - r[k];
                r[k] = value;
            }
            session_->setFrameRect(frame, r);
        });
    }
    sec->addLayout(grid);
    commandButton(sec, "file.placeEmbedded", nullptr, filled ? tr("Remplacer l'image…") : tr("Importer une image…"));
    if (!filled) return;
    const std::pair<img::FrameFit, QString> fits[] = {{img::FrameFit::Fill, tr("Remplir le cadre proportionnellement")},
                                                      {img::FrameFit::FrameToContent, tr("Adapter le cadre au contenu")},
                                                      {img::FrameFit::Center, tr("Centrer le contenu dans le cadre")}};
    for (const auto& [how, label] : fits) {
        auto* b = new QPushButton(label);
        b->setObjectName(QStringLiteral("frameFit%1").arg(int(how)));
        b->setEnabled(!locked);
        connect(b, &QPushButton::clicked, this, [this, frame, how = how] { session_->fitFrame(frame, how); });
        sec->addWidget(b);
    }
}

// Aspect d'un calque de forme, comme Photoshop : Fond (couleur), Contour (couleur ou aucune, épaisseur), puis le
// type de trait, l'alignement, les extrémités et les angles. Chaque changement : un état « Modifier le calque de forme »
void PropertiesPanel::shapeAppearance(QVBoxLayout* v, int index)
{
    Session* s = session_;
    const img::Layer& l = s->doc().layer(index);
    QVBoxLayout* sec = section(v, tr("Aspect"));
    const auto swatch = [](QToolButton* b, std::optional<QColor> c) {
        b->setFixedSize(28, 20);
        if (c) {
            b->setIcon(QIcon());
            b->setStyleSheet(QStringLiteral("QToolButton { background: %1; border: 1px solid #888; }").arg(c->name()));
        } else {
            QPixmap none(24, 16);
            none.fill(Qt::white);
            QPainter p(&none);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(QColor(220, 40, 40), 2));
            p.drawLine(QPointF(1, 15), QPointF(23, 1));
            p.end();
            b->setIcon(QIcon(none));
            b->setIconSize(none.size());
            b->setStyleSheet(QStringLiteral("QToolButton { border: 1px solid #888; }"));
        }
    };
    const auto rgb = [](const std::array<float, 3>& c) { return QColor::fromRgbF(c[0], c[1], c[2]); };
    auto* row = new QHBoxLayout;
    // Fond : la couleur unie du calque (un dégradé ou un motif n'a pas de pastille, comme ailleurs dans Imagine)
    auto* fill = new QToolButton;
    fill->setObjectName(QStringLiteral("shapeFillColor"));
    fill->setToolTip(tr("Définir le type de fond de la forme"));
    const bool solid = l.fill->kind == img::FillContent::Kind::Solid;
    swatch(fill, solid ? std::optional(rgb(l.fill->color)) : std::nullopt);
    connect(fill, &QToolButton::clicked, this, [this, index, rgb] {
        Session* ss = session_;
        if (!ss || index >= ss->doc().layerCount() || !ss->doc().layer(index).fill) return;
        const QColor c = ColorPickerDialog::getColor(rgb(ss->doc().layer(index).fill->color), this, tr("Sélecteur de couleurs (couleur de fond)"));
        if (c.isValid()) ss->setShapeColor(index, {static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue()), 255});
    });
    row->addWidget(fill);
    // Contour : sa couleur (menu : Aucune couleur, Couleur…) et son épaisseur
    auto* stroke = new QToolButton;
    stroke->setObjectName(QStringLiteral("shapeStrokeColor"));
    stroke->setToolTip(tr("Définir le type de contour de la forme"));
    stroke->setPopupMode(QToolButton::InstantPopup);
    swatch(stroke, l.stroke ? std::optional(rgb(l.stroke->color)) : std::nullopt);
    const auto current = [this, index]() -> std::optional<img::ShapeStroke> {
        Session* ss = session_;
        if (!ss || index >= ss->doc().layerCount()) return std::nullopt;
        return ss->doc().layer(index).stroke;
    };
    const auto set = [this, index](std::optional<img::ShapeStroke> st) {
        if (Session* ss = session_; ss && index < ss->doc().layerCount()) ss->setShapeStroke(index, std::move(st));
    };
    {
        auto* menu = new QMenu(stroke);
        menu->addAction(tr("Aucune couleur"), this, [set] { set(std::nullopt); })->setObjectName(QStringLiteral("shapeStrokeNone"));
        menu->addAction(tr("Couleur…"), this, [this, current, set, rgb] {
            std::optional<img::ShapeStroke> st = current();
            const QColor c = ColorPickerDialog::getColor(st ? rgb(st->color) : QColor(Qt::black), this, tr("Sélecteur de couleurs (couleur du contour)"));
            if (!c.isValid()) return;
            img::ShapeStroke n = st.value_or(img::ShapeStroke{});
            n.color = {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())};
            set(n);
        });
        stroke->setMenu(menu);
    }
    row->addWidget(stroke);
    auto* width = new QDoubleSpinBox;
    width->setObjectName(QStringLiteral("shapeStrokeWidth"));
    width->setRange(0, 1000);
    width->setDecimals(2);
    width->setSuffix(tr(" px"));
    width->setKeyboardTracking(false);
    width->setValue(l.stroke ? l.stroke->width : 1);
    width->setEnabled(l.stroke.has_value());
    connect(width, &QDoubleSpinBox::valueChanged, this, [current, set](double w) {
        std::optional<img::ShapeStroke> st = current();
        if (!st || w <= 0) return;
        st->width = static_cast<float>(w);
        set(st);
    });
    row->addWidget(width);
    row->addStretch(1);
    sec->addLayout(row);
    // Type, alignement, extrémités, angles
    auto* grid = new QGridLayout;
    const auto combo = [&](const char* name, const QStringList& items, int value, int r, int c, const QString& tip,
                           std::function<void(img::ShapeStroke&, int)> apply) {
        auto* box = new QComboBox;
        box->setObjectName(QLatin1String(name));
        box->addItems(items);
        box->setCurrentIndex(value);
        box->setToolTip(tip);
        box->setEnabled(l.stroke.has_value());
        connect(box, &QComboBox::currentIndexChanged, this, [current, set, apply](int i) {
            std::optional<img::ShapeStroke> st = current();
            if (!st || i < 0) return;
            apply(*st, i);
            set(st);
        });
        grid->addWidget(box, r, c);
    };
    const img::ShapeStroke st = l.stroke.value_or(img::ShapeStroke{});
    const int dash = st.dashes.empty() ? 0 : st.dashes == img::strokeDashes(2) ? 2 : 1;
    combo("shapeStrokeDash", {tr("Trait plein"), tr("Tirets"), tr("Points")}, dash, 0, 0, tr("Définir le type de contour de la forme"),
          [](img::ShapeStroke& s2, int i) {
              s2.dashes = img::strokeDashes(i);
              if (i == 2) s2.cap = img::LineCap::Round; // les points de Photoshop ont des extrémités arrondies
          });
    combo("shapeStrokeAlign", {tr("Intérieur"), tr("Centre"), tr("Extérieur")}, static_cast<int>(st.align), 0, 1, tr("Définir le type d'alignement du contour de la forme"),
          [](img::ShapeStroke& s2, int i) { s2.align = static_cast<img::StrokeAlign>(i); });
    combo("shapeStrokeCap", {tr("Plates"), tr("Arrondies"), tr("Carrées")}, static_cast<int>(st.cap), 1, 0, tr("Définir le type d'extrémités du contour de la forme"),
          [](img::ShapeStroke& s2, int i) { s2.cap = static_cast<img::LineCap>(i); });
    combo("shapeStrokeJoin", {tr("Onglet"), tr("Arrondis"), tr("Biseautés")}, static_cast<int>(st.join), 1, 1, tr("Définir le type d'angles du contour de la forme"),
          [](img::ShapeStroke& s2, int i) { s2.join = static_cast<img::LineJoin>(i); });
    sec->addLayout(grid);
}

// Forme d'un calque de forme dynamique (section « Shape » de PhotoCraft) : L et H, puis pour un rectangle le rayon de
// tous les angles et celui de chaque angle (haut gauche, haut droit, bas gauche, bas droit). Un état par saisie
// Section Dégradé d'un calque Dégradé (PhotoCraft, gradient_ui/properties_panel.rs) : la barre des arrêts, puis les
// options du remplissage (Style, Angle, Échelle, Inverser, Tramage, Aligner sur le calque, Réinitialiser l'alignement).
// Chaque modification est un état d'historique ; un glisser dans la barre s'y montre en direct et s'inscrit au relâchement
void PropertiesPanel::gradientSection(QVBoxLayout* v, int index)
{
    const img::FillContent fill = *session_->doc().layer(index).fill;
    QVBoxLayout* sec = section(v, tr("Dégradé"));
    // Le dégradé modifié du calque, s'il l'a toujours ; commit inscrit l'état
    const auto current = [this, index, uid = session_->doc().layer(index).uid]() -> const img::FillContent* {
        Session* ss = session_;
        if (!ss || index != ss->doc().activeOrNone() || ss->doc().layer(index).uid != uid) return nullptr;
        const img::Layer& l = ss->doc().layer(index);
        return l.fill && l.fill->kind == img::FillContent::Kind::Gradient ? l.fill.get() : nullptr;
    };
    const auto edit = [this, index, current](const QString& label, const std::function<void(img::FillContent&)>& change) {
        const img::FillContent* cur = current();
        if (!cur || rebuilding_) return;
        img::FillContent n = *cur;
        change(n);
        if (img::encodeFill(n) == img::encodeFill(*cur)) return;
        session_->setLayerFill(index, n);
        session_->commit(label);
        emit session_->layersChanged();
    };
    auto* bar = new GradientBar(img::fillGradientPreset(fill), Qt::black, Qt::white);
    bar->setObjectName(QStringLiteral("propertiesGradientBar"));
    const auto showSelection = [bar, s = session_, uid = session_->doc().layer(index).uid] {
        if (!s || !s->doc().activeLayer() || s->doc().activeLayer()->uid != uid) return;
        const auto sel = s->gradientSelection();
        const QSignalBlocker block(bar);
        bar->select({sel.opacity ? GradientBar::Row::Opacity : GradientBar::Row::Color, sel.index, sel.midpoint});
    };
    showSelection();
    connect(session_, &Session::gradientSelectionChanged, bar, showSelection);
    const auto shareSelection = [bar, s = session_, uid = session_->doc().layer(index).uid] {
        if (!s || !s->doc().activeLayer() || s->doc().activeLayer()->uid != uid) return;
        // L'ajout ou le retrait sélectionne avant de publier le nouveau dégradé. Attendre alors changed.
        const auto& fill = s->doc().activeLayer()->fill;
        if (!fill || bar->gradient().colors.size() != fill->stops.size() ||
            bar->gradient().opacity.size() != (fill->opacity.empty() ? 2 : fill->opacity.size())) return;
        const auto sel = bar->selection();
        s->selectGradientStop({sel.midpoint, sel.index, sel.row == GradientBar::Row::Opacity});
    };
    connect(bar, &GradientBar::selectionChanged, bar, shareSelection);
    bar->setMethod(fill.method);
    sec->addWidget(bar);
    // Inscrire le geste dès le relâchement, après le retrait éventuel d’un arrêt. Un aperçu différé
    // risquerait de rétablir les anciennes valeurs après une commande de la barre contextuelle.
    auto before = std::make_shared<std::optional<img::FillContent>>();
    const auto commitBar = [this, before, current] {
        if (!*before) return;
        const auto* cur = current();
        const bool changed = cur && img::encodeFill(*cur) != img::encodeFill(**before);
        before->reset();
        if (!changed) return;
        session_->commit(tr("Modifier le remplissage en dégradé"));
        emit session_->layersChanged();
    };
    connect(bar, &GradientBar::changed, this, [this, bar, index, before, current, commitBar, shareSelection] {
        const img::FillContent* cur = current();
        if (!cur) return;
        if (!*before) *before = *cur;
        img::FillContent n = *cur;
        img::setFillGradient(n, bar->gradient(), {0, 0, 0}, {1, 1, 1});
        session_->setLayerFill(index, n);
        shareSelection();
        if (!bar->dragging()) commitBar();
    });
    connect(bar, &GradientBar::dragFinished, this, commitBar);

    sec->addWidget(new QLabel(tr("Options")));
    // Style : les cinq boutons de la barre d'options
    auto* styleRow = new QHBoxLayout;
    styleRow->addWidget(new QLabel(tr("Style")));
    const QString names[5] = {tr("Dégradé linéaire"), tr("Dégradé radial"), tr("Dégradé angulaire"), tr("Dégradé réfléchi"), tr("Dégradé en losange")};
    for (int i = 0; i < 5; ++i) {
        auto* b = new QToolButton;
        b->setObjectName(QStringLiteral("propertiesGradientStyle%1").arg(i));
        b->setIcon(gradientStyleIcon(static_cast<img::GradientType>(i), QSize(18, 18)));
        b->setToolTip(names[i]);
        b->setAccessibleName(names[i]);
        b->setAutoRaise(true);
        b->setCheckable(true);
        b->setAutoExclusive(true);
        b->setChecked(static_cast<int>(fill.style) == i);
        connect(b, &QToolButton::clicked, this, [this, index, edit, i] {
            const img::Document& d = session_->doc();
            const img::Rect frame = img::fillFrame(d.layer(index), d.bounds());
            // Comme dans la barre d'options : le début et la fin restent où ils sont
            edit(tr("Modifier le style de dégradé"), [frame, i](img::FillContent& f) {
                const img::GradientLine line = img::gradientHandles(f, frame);
                f.style = static_cast<img::GradientType>(i);
                img::placeGradient(f, frame, line.start, line.end);
            });
        });
        styleRow->addWidget(b);
    }
    styleRow->addStretch(1);
    sec->addLayout(styleRow);
    // Angle : -180 à 180 degrés ; Échelle : 10 à 150 % (ceux de Photoshop)
    auto* angleRow = new QHBoxLayout;
    angleRow->addWidget(new QLabel(tr("Angle")));
    auto* angle = new QDoubleSpinBox;
    angle->setObjectName(QStringLiteral("propertiesGradientAngle"));
    angle->setRange(-180, 180);
    angle->setDecimals(1);
    angle->setSuffix(QStringLiteral(" °"));
    angle->setKeyboardTracking(false);
    angle->setValue(std::remainder(fill.angle, 360.0f));
    angle->setAccessibleName(tr("Angle"));
    auto* dial = new AngleDial;
    dial->setObjectName(QStringLiteral("propertiesGradientDial"));
    dial->setAngle(fill.angle);
    angleRow->addWidget(dial);
    auto initialAngle = std::make_shared<std::optional<float>>();
    connect(dial, &AngleDial::moved, this, [this, index, dial, angle, current, initialAngle](double a) {
        const auto* cur = current();
        if (!cur) return;
        if (!dial->dragging()) {
            angle->setValue(a);
            return;
        }
        if (!*initialAngle) *initialAngle = cur->angle;
        auto n = *cur;
        n.angle = static_cast<float>(a);
        if (std::remainder(n.angle - **initialAngle, 360.f) == 0) n.angle = **initialAngle;
        session_->setLayerFill(index, n);
        const QSignalBlocker block(angle);
        angle->setValue(a);
    });
    connect(dial, &AngleDial::finished, this, [this, current, initialAngle] {
        const auto* cur = current();
        const bool changed = cur && *initialAngle && cur->angle != **initialAngle;
        initialAngle->reset();
        if (!changed) return;
        session_->commit(tr("Modifier l'angle du dégradé"));
        emit session_->layersChanged();
    });
    connect(angle, &QDoubleSpinBox::valueChanged, dial, &AngleDial::setAngle);
    connect(angle, &QDoubleSpinBox::valueChanged, this, [this, edit](double a) {
        edit(tr("Modifier l'angle du dégradé"), [a](img::FillContent& f) { f.angle = static_cast<float>(a); });
    });
    angleRow->addWidget(angle);
    angleRow->addStretch(1);
    sec->addLayout(angleRow);
    auto* scaleRow = new QHBoxLayout;
    scaleRow->addWidget(new QLabel(tr("Échelle")));
    auto* scale = new QDoubleSpinBox;
    scale->setObjectName(QStringLiteral("propertiesGradientScale"));
    scale->setRange(10, 150);
    scale->setDecimals(0);
    scale->setSuffix(tr(" %"));
    scale->setKeyboardTracking(false);
    scale->setValue(fill.scale * 100);
    scale->setAccessibleName(tr("Échelle"));
    connect(scale, &QDoubleSpinBox::valueChanged, this, [this, edit](double pc) {
        edit(tr("Modifier le remplissage en dégradé"), [pc](img::FillContent& f) { f.scale = static_cast<float>(pc / 100); });
    });
    scaleRow->addWidget(scale);
    scaleRow->addStretch(1);
    sec->addLayout(scaleRow);
    auto* checks = new QHBoxLayout;
    auto* reverse = new QCheckBox(tr("Inverser"));
    reverse->setObjectName(QStringLiteral("propertiesGradientReverse"));
    reverse->setChecked(fill.reverse);
    connect(reverse, &QCheckBox::toggled, this, [this, edit](bool on) {
        edit(on ? tr("Inversion du dégradé activée") : tr("Inversion du dégradé désactivée"), [on](img::FillContent& f) { f.reverse = on; });
    });
    auto* dither = new QCheckBox(tr("Tramage"));
    dither->setObjectName(QStringLiteral("propertiesGradientDither"));
    dither->setChecked(fill.dither);
    connect(dither, &QCheckBox::toggled, this, [this, edit](bool on) {
        edit(tr("Modifier le remplissage en dégradé"), [on](img::FillContent& f) { f.dither = on; });
    });
    checks->addWidget(reverse);
    checks->addWidget(dither);
    checks->addStretch(1);
    sec->addLayout(checks);
    auto* align = new QCheckBox(tr("Aligner sur le calque"));
    align->setObjectName(QStringLiteral("propertiesGradientAlign"));
    align->setChecked(fill.align);
    connect(align, &QCheckBox::toggled, this, [this, edit](bool on) {
        edit(tr("Modifier le remplissage en dégradé"), [on](img::FillContent& f) { f.align = on; });
    });
    sec->addWidget(align);
    auto* reset = new QPushButton(tr("Réinitialiser l'alignement"));
    reset->setObjectName(QStringLiteral("propertiesGradientResetAlignment"));
    reset->setEnabled(fill.offsetX != 0 || fill.offsetY != 0);
    connect(reset, &QPushButton::clicked, this, [this, edit] {
        edit(tr("Réinitialiser l'alignement"), [](img::FillContent& f) { f.offsetX = f.offsetY = 0; });
    });
    sec->addWidget(reset);
}

void PropertiesPanel::liveShapeSection(QVBoxLayout* v, int index)
{
    const img::LiveShape live = *img::liveShape(*session_->doc().layer(index).vmask);
    QVBoxLayout* sec = section(v, tr("Forme"));
    const auto edit = [this, index](const std::function<void(img::LiveShape&)>& change) {
        Session* ss = session_;
        if (!ss || index >= ss->doc().layerCount() || !ss->doc().layer(index).vmask) return;
        const img::LiveShape* cur = img::liveShape(*ss->doc().layer(index).vmask);
        if (!cur) return;
        img::LiveShape n = *cur;
        change(n);
        ss->editLiveShape(index, n);
    };
    const auto field = [this](const char* name, double value, double lo, double hi, int decimals, const QString& tip) {
        auto* b = new QDoubleSpinBox;
        b->setObjectName(QLatin1String(name));
        b->setRange(lo, hi);
        b->setDecimals(decimals);
        b->setSuffix(tr(" px"));
        b->setKeyboardTracking(false);
        b->setValue(value);
        b->setToolTip(tip);
        b->setAccessibleName(tip);
        return b;
    };
    if (live.kind == img::LiveShape::Kind::Line) {
        // Trait : son épaisseur seule (les pointes de flèche restent dans la barre d'options)
        auto* row = new QHBoxLayout;
        auto* weight = field("liveShapeWeight", live.weight, 0, 1000, 2, tr("Épaisseur"));
        connect(weight, &QDoubleSpinBox::valueChanged, this, [edit](double x) { edit([x](img::LiveShape& n) { n.weight = x; }); });
        row->addWidget(new QLabel(tr("Épaisseur")));
        row->addWidget(weight);
        row->addStretch(1);
        sec->addLayout(row);
        return;
    }
    auto* size = new QHBoxLayout;
    auto* w = field("liveShapeWidth", live.rect[2], 1, 300000, 0, tr("Largeur"));
    auto* h = field("liveShapeHeight", live.rect[3], 1, 300000, 0, tr("Hauteur"));
    connect(w, &QDoubleSpinBox::valueChanged, this, [edit](double x) { edit([x](img::LiveShape& n) { n.rect[2] = std::round(x); }); });
    connect(h, &QDoubleSpinBox::valueChanged, this, [edit](double x) { edit([x](img::LiveShape& n) { n.rect[3] = std::round(x); }); });
    size->addWidget(new QLabel(tr("L :")));
    size->addWidget(w);
    size->addWidget(new QLabel(tr("H :")));
    size->addWidget(h);
    size->addStretch(1);
    sec->addLayout(size);
    if (live.kind == img::LiveShape::Kind::Triangle || live.kind == img::LiveShape::Kind::Polygon) {
        // Rayon des angles (une étoile : de ses pointes), puis Côtés et Rapport de l'étoile d'un polygone
        auto* grid = new QGridLayout;
        auto* radius = field("liveShapeCornerRadius", live.cornerRadius, 0, 150000, 2, tr("Rayon des angles"));
        connect(radius, &QDoubleSpinBox::valueChanged, this, [edit](double r) { edit([r](img::LiveShape& n) { n.cornerRadius = r; }); });
        grid->addWidget(new QLabel(tr("Rayon des angles")), 0, 0);
        grid->addWidget(radius, 0, 1);
        if (live.kind == img::LiveShape::Kind::Polygon) {
            auto* sides = new QSpinBox;
            sides->setObjectName(QStringLiteral("liveShapeSides"));
            sides->setRange(3, 100);
            sides->setKeyboardTracking(false);
            sides->setValue(live.sides);
            sides->setAccessibleName(tr("Côtés"));
            connect(sides, &QSpinBox::valueChanged, this, [edit](int k) { edit([k](img::LiveShape& n) { n.sides = k; }); });
            grid->addWidget(new QLabel(tr("Côtés")), 1, 0);
            grid->addWidget(sides, 1, 1);
            auto* ratio = new QDoubleSpinBox;
            ratio->setObjectName(QStringLiteral("liveShapeStarRatio"));
            ratio->setRange(1, 100);
            ratio->setDecimals(0);
            ratio->setSuffix(QStringLiteral(" %"));
            ratio->setKeyboardTracking(false);
            ratio->setValue(live.starRatio * 100);
            ratio->setAccessibleName(tr("Rapport de l'étoile"));
            connect(ratio, &QDoubleSpinBox::valueChanged, this, [edit](double r) { edit([r](img::LiveShape& n) { n.starRatio = r / 100; }); });
            grid->addWidget(new QLabel(tr("Rapport de l'étoile")), 2, 0);
            grid->addWidget(ratio, 2, 1);
        }
        sec->addLayout(grid);
        return;
    }
    if (live.kind != img::LiveShape::Kind::Rect) return;
    auto* grid = new QGridLayout;
    // Le champ commun montre le rayon haut gauche, comme PhotoCraft
    auto* all = field("liveShapeRadius", live.radii[0], 0, 150000, 2, tr("Rayon des angles"));
    connect(all, &QDoubleSpinBox::valueChanged, this, [edit](double r) { edit([r](img::LiveShape& n) { n.radii = {r, r, r, r}; }); });
    grid->addWidget(new QLabel(tr("Rayon des angles")), 0, 0);
    grid->addWidget(all, 0, 1);
    // Ordre de PhotoCraft ; les rayons sont rangés haut gauche, haut droit, bas droit, bas gauche
    const struct { const char* name; QString label; int corner; } corners[] = {
        {"liveShapeRadiusTopLeft", tr("Haut gauche"), 0},
        {"liveShapeRadiusTopRight", tr("Haut droit"), 1},
        {"liveShapeRadiusBottomLeft", tr("Bas gauche"), 3},
        {"liveShapeRadiusBottomRight", tr("Bas droit"), 2},
    };
    int row = 1;
    for (const auto& c : corners) {
        auto* b = field(c.name, live.radii[c.corner], 0, 150000, 2, c.label);
        const int corner = c.corner;
        connect(b, &QDoubleSpinBox::valueChanged, this, [edit, corner](double r) { edit([r, corner](img::LiveShape& n) { n.radii[corner] = r; }); });
        grid->addWidget(new QLabel(c.label), row, 0);
        grid->addWidget(b, row++, 1);
    }
    sec->addLayout(grid);
}

// Densité (%) et Contour progressif (px) d'un masque : curseur et champ, comme dans Photoshop ; le glisser change
// l'aspect, le lâcher fait un état d'historique. Noms : <prefix>Density, <prefix>Feather (+ « Field » pour les champs)
void PropertiesPanel::maskSliders(QObject* context, QVBoxLayout* sec, const QString& prefix, float density, float feather, bool enabled,
                                  const std::function<void(float, float, bool)>& set, const std::function<void()>& commit)
{
    auto* grid = new QGridLayout;
    grid->setColumnStretch(1, 1);
    struct Row {
        QString name, label, suffix;
        double max, value;
        int decimals;
    };
    const Row rows[] = {{prefix + QStringLiteral("Density"), tr("Densité :"), QStringLiteral(" %"), 100, std::round(density * 100.0), 0},
                        {prefix + QStringLiteral("Feather"), tr("Contour progressif :"), QStringLiteral(" px"), 1000, feather, 1}};
    QSlider* sliders[2] = {};
    QDoubleSpinBox* spins[2] = {};
    for (int k = 0; k < 2; ++k) {
        const Row& r = rows[k];
        grid->addWidget(new QLabel(r.label), k, 0);
        auto* slider = new ScaledSlider(k == 1 ? TrackScale::Cube : TrackScale::Linear);
        slider->setObjectName(r.name);
        const double scale = r.decimals ? 10.0 : 1.0; // contour progressif : dixièmes de pixel
        slider->setRange(0, static_cast<int>(r.max * scale));
        slider->setValue(static_cast<int>(std::lround(r.value * scale)));
        grid->addWidget(slider, k, 1);
        auto* spin = new QDoubleSpinBox;
        spin->setObjectName(r.name + QStringLiteral("Field"));
        spin->setRange(0, r.max);
        spin->setDecimals(r.decimals);
        spin->setSuffix(r.suffix);
        spin->setValue(r.value);
        spin->setKeyboardTracking(false);
        spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spin->setFixedWidth(72);
        grid->addWidget(spin, k, 2);
        slider->setEnabled(enabled);
        spin->setEnabled(enabled);
        sliders[k] = slider;
        spins[k] = spin;
    }
    sec->addLayout(grid);
    QSlider* ds = sliders[0];
    QSlider* fs = sliders[1];
    const auto values = [ds, fs] { return std::pair{ds->value() / 100.f, fs->value() / 10.f}; };
    for (int k = 0; k < 2; ++k) {
        QSlider* slider = sliders[k];
        QDoubleSpinBox* spin = spins[k];
        const double scale = k == 1 ? 10.0 : 1.0;
        QObject::connect(slider, &QSlider::valueChanged, context, [slider, spin, scale, values, set] {
            const QSignalBlocker b(spin);
            spin->setValue(slider->value() / scale);
            const auto [d, f] = values();
            set(d, f, !slider->isSliderDown());
        });
        QObject::connect(slider, &QSlider::sliderReleased, context, commit);
        QObject::connect(spin, &QDoubleSpinBox::valueChanged, context, [slider, spin, scale, values, set] {
            {
                const QSignalBlocker b(slider);
                slider->setValue(static_cast<int>(std::lround(spin->value() * scale)));
            }
            const auto [d, f] = values();
            set(d, f, true);
        });
    }
}

// Densité et contour progressif du masque vectoriel (ou du tracé d'un calque de forme), s'il y en a un
void PropertiesPanel::vectorMaskSection(QVBoxLayout* v)
{
    const img::Layer* l = session_ ? session_->doc().activeLayer() : nullptr;
    if (!l || !l->vmask) return;
    QVBoxLayout* sec = section(v, tr("Masque vectoriel"));
    maskSliders(this, sec, QStringLiteral("vectorMask"), l->vmask->density, l->vmask->feather, true, [this](float d, float f, bool validate) {
        if (session_) session_->setVectorMaskProperties(d, f, validate);
    }, [this] {
        if (session_) session_->commitMaskEdit();
    });
}

void PropertiesPanel::maskBody(QVBoxLayout* v)
{
    QVBoxLayout* sec = section(v, tr("Masque de fusion"));
    const img::Layer* l = session_ ? session_->doc().activeLayer() : nullptr;
    maskSliders(this, sec, QStringLiteral("mask"), l && l->mask ? l->mask->density : 1.f, l && l->mask ? l->mask->feather : 0.f, l && l->mask,
                [this](float d, float f, bool validate) {
                    if (session_) session_->setMaskProperties(d, f, validate);
                }, [this] {
                    if (session_) session_->commitMaskEdit();
                });
    auto* refine = new QHBoxLayout;
    refine->addWidget(new QLabel(tr("Affiner :")));
    commandButton(refine, "select.selectAndMask");
    commandButton(refine, "select.colorRange");
    commandButton(refine, "image.adjustments.invert");
    sec->addLayout(refine);
    // Charger la sélection, Appliquer, Activer/Désactiver, Supprimer
    auto* row = new QHBoxLayout;
    auto* load = new QToolButton;
    load->setObjectName(QStringLiteral("maskLoadSelection"));
    load->setIcon(icons::get(QStringLiteral("square-dashed")));
    load->setToolTip(tr("Charger la sélection à partir du masque"));
    load->setAutoRaise(true);
    connect(load, &QToolButton::clicked, this, [this] {
        if (session_) session_->selectFromLayer(session_->doc().active(), true);
    });
    row->addWidget(load);
    commandButton(row, "layer.layerMask.apply", "square-plus");
    commandButton(row, "layer.layerMask.enabled", "eye");
    commandButton(row, "layer.layerMask.delete", "trash-2");
    row->addStretch(1);
    sec->addLayout(row);
    vectorMaskSection(v);
}
