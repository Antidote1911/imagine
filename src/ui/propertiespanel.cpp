#include "propertiespanel.h"
#include "dashdialog.h"
#include "characterpanel.h"
#include "paragraphpanel.h"
#include "preferences.h"
#include "toolstate.h"
#include "textlayeroptions.h"
#include "actionrecorder.h"
#include "angledial.h"
#include "curveeditor.h"
#include <QCheckBox>
#include <QMessageBox>
#include "core/livegradient.h"
#include "core/filllayer.h"
#include "optionsbar.h"
#include "gradienteditor.h"

#include "scaledslider.h"
#include "valuescrub.h"
#include "core/smartobject.h"
#include "adjustdialogs.h"
#include "adjusticon.h"
#include "colorpicker.h"

#include "icons.h"
#include "imagedialogs.h"
#include "imagepick.h"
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
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSlider>
#include <QStandardItemModel>
#include <QStatusTipEvent>
#include <QTabBar>
#include <QToolButton>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>
#include <numbers>
#include <utility>

namespace {

// Le cadre de la section Transformer : les pixels du calque, ou pour un calque de forme le cadre de son tracé
// (PhotoCraft : bounds of the path), arrondi aux pixels qui le contiennent
img::Rect layerBox(const img::Layer& l)
{
    if (l.shape && l.vmask)
        if (const auto cb = l.vmask->path.curveBounds()) { // la courbe, sans ses tangentes (PhotoCraft #33438)
            constexpr double slack = 1e-6; // l'arrondi du calcul d'un sommet ne prend pas un pixel de plus
            const int x0 = static_cast<int>(std::floor((*cb)[0] + slack)), y0 = static_cast<int>(std::floor((*cb)[1] + slack));
            const int x1 = static_cast<int>(std::ceil((*cb)[2] - slack)), y1 = static_cast<int>(std::ceil((*cb)[3] - slack));
            return {x0, y0, std::max(1, x1 - x0), std::max(1, y1 - y0)};
        }
    return img::contentBounds(l);
}

img::Rect transformBox(const Session& s)
{
    const auto& d = s.doc();
    const auto members = s.transformMembers();
    if (members.empty()) {
        if (const auto whole = s.wholeTransformBounds()) return *whole; // ses pixels flottent dans la boîte
        return layerBox(*d.activeLayer());
    }
    img::Rect box;
    for (int i : members) box = box.united(layerBox(d.layer(i)));
    return box;
}

// Le cadre des courbes, sans leurs tangentes, comme celui du tracé entier (PhotoCraft #33438) ; un côté plat vaut 0.
std::optional<QRectF> componentBounds(const img::Path* path, const std::vector<int>& ids)
{
    if (!path) return std::nullopt;
    img::Path selected;
    for (int id : ids) {
        if (id < 0 || id >= int(path->subpaths.size())) return std::nullopt;
        selected.subpaths.push_back(path->subpaths[id]);
    }
    const auto b = selected.curveBounds();
    if (!b) return std::nullopt;
    const auto side = [](double from, double to) { return to - from > 1e-6 ? to - from : 0; };
    return QRectF((*b)[0], (*b)[1], side((*b)[0], (*b)[2]), side((*b)[1], (*b)[3]));
}

// Ces calques partagent les mêmes commandes. Seuls le cadre et la liste des actions disponibles varient.
enum class LayerPage { Other, Pixels, Text, Group };

LayerPage layerPage(const Session& s)
{
    const img::Document& d = s.doc();
    const img::Layer* l = d.activeLayer();
    if (!l || l->background || l->artboard || l->adjustment || l->shape || l->fill || l->smart || l->frame || l->vmask || img::frameOf(d, d.active()) >= 0)
        return LayerPage::Other;
    return l->text ? LayerPage::Text : l->group ? LayerPage::Group : LayerPage::Pixels;
}

// Page de plusieurs calques (PhotoCraft #25385), pour les paires mesurées dans l'application de référence : deux objets
// dynamiques, un objet dynamique ou un texte avec un calque de pixels n'ont pas de propriétés (-1) ; une forme
// dynamique avec un calque de pixels montre la page de la forme. Les autres sélections gardent celle du calque actif.
std::optional<int> mixedPage(const img::Document& d)
{
    const auto selected = d.selectedLayers();
    if (selected.size() != 2) return std::nullopt;
    int raster = 0, text = 0, smart = 0, live = -1;
    for (const int i : selected) {
        const img::Layer& l = d.layer(i);
        if (!d.shown(i) || l.frame || l.artboard || l.background || l.group || l.adjustment || l.filterLayer) return std::nullopt;
        if (l.text) ++text;
        else if (l.smart) ++smart;
        else if (l.shape && l.vmask && img::liveShape(*l.vmask) && live < 0) live = i;
        else if (l.shape || l.fill) return std::nullopt;
        else ++raster;
    }
    if (live >= 0) return raster == 1 ? std::optional(live) : std::nullopt;
    if (smart == 2 || (raster == 1 && smart + text == 1)) return -1;
    return std::nullopt;
}

// Les calques de pixels, de texte et les objets dynamiques n'ont rien à combiner
bool canCombine(const img::Document& d)
{
    const auto selected = d.selectedLayers();
    return selected.size() > 1 && std::any_of(selected.begin(), selected.end(), [&](int i) {
        const img::Layer& l = d.layer(i);
        return !l.text && !l.smart && (l.group || l.adjustment || l.fill || l.shape || l.filterLayer);
    });
}

// PhotoCraft passe à deux colonnes à 360 points. Laisser aussi la place aux libellés traduits.
class QuickActions : public QWidget {
public:
    QuickActions()
    {
        grid_->setContentsMargins(0, 0, 0, 0);
        grid_->setColumnStretch(0, 1);
    }

    void add(QAction* action, const char* id, const QString& label)
    {
        auto* button = new QPushButton(label, this);
        button->setObjectName(QLatin1String(id));
        button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
        button->setToolTip(label);
        connect(button, &QPushButton::clicked, action, &QAction::trigger);
        buttons_.push_back(button);
        grid_->addWidget(button, grid_->count(), 0);
    }

private:
    void resizeEvent(QResizeEvent*) override
    {
        const int columns = width() >= 360 ? 2 : 1;
        const int cell = (width() - (columns - 1) * grid_->horizontalSpacing()) / columns;
        for (auto* b : buttons_) {
            QString title = b->toolTip();
            const auto metrics = b->fontMetrics();
            if (metrics.horizontalAdvance(title) > cell - 16) {
                // Dans les deux colonnes, couper les longues traductions entre deux mots.
                const int mid = title.size() / 2;
                int cut = -1;
                for (int i = 0; i < title.size(); ++i)
                    if (title[i].isSpace() && (cut < 0 || std::abs(i - mid) < std::abs(cut - mid))) cut = i;
                if (cut > 0) title[cut] = QLatin1Char('\n');
            }
            if (title != b->text()) b->setText(title);
        }
        if (columns == columns_) return;
        columns_ = columns;
        grid_->setColumnStretch(1, columns - 1);
        for (int i = 0; i < buttons_.size(); ++i) {
            grid_->removeWidget(buttons_[i]);
            grid_->addWidget(buttons_[i], i / columns, i % columns);
        }
    }

    QGridLayout* grid_ = new QGridLayout(this);
    QList<QPushButton*> buttons_;
    int columns_ = 1;
};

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
    f->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    f->setMinimumWidth(68);
    return f;
}

// Les champs affichent l'unité des règles. Conserver la valeur en pixels tant que le nombre
// affiché n'a pas changé, y compris si sa représentation en pouces ou en cm a été arrondie.
class RulerField final : public QDoubleSpinBox {
public:
    RulerField(const QString& name, int unit, double extent, double resolution, double value, double minimum, double maximum)
        : factor_(Preferences::unitPixels(unit, extent, resolution)), extent_(unit == 6 ? 0 : extent),
          ofLayer_(name == QLatin1String("width") || name == QLatin1String("height"))
    {
        setObjectName(name);
        setDecimals(Preferences::unitDecimals(unit));
        setSuffix(unit == 6 ? QStringLiteral(" %") : CropSettings::unitSuffix(unit));
        setRange(minimum / factor_, maximum / factor_);
        setSingleStep(std::pow(10., -decimals()));
        setKeyboardTracking(false);
        setButtonSymbols(QAbstractSpinBox::NoButtons);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setMinimumWidth(68);
        showPixels(value);
    }

    void showPixels(double px)
    {
        const QSignalBlocker block(this);
        pixels_ = px;
        setValue(px / factor_);
        shown_ = value();
    }

    double pixels() const { return value() == shown_ ? pixels_ : value() * factor_; }

protected:
    // Un pourcentage tapé : de la taille du calque pour L et H, de la zone de travail pour X et Y (PhotoCraft #10784)
    std::optional<double> share(const QString& text) const
    {
        const qsizetype at = text.indexOf(QLatin1Char('%'));
        if (extent_ == 0 || at < 0) return std::nullopt;
        bool ok = false;
        const double percent = text.left(at).trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
        return ok ? std::optional(percent / 100 * (ofLayer_ ? pixels_ : extent_) / factor_) : std::nullopt;
    }
    QValidator::State validate(QString& text, int& pos) const override { return share(text) ? QValidator::Acceptable : QDoubleSpinBox::validate(text, pos); }
    double valueFromText(const QString& text) const override
    {
        const auto part = share(text);
        return part ? std::clamp(*part, minimum(), maximum()) : QDoubleSpinBox::valueFromText(text);
    }

private:
    double factor_, extent_; // extent_ 0 : le champ est déjà en pourcentage
    bool ofLayer_;
    double pixels_, shown_;
};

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

PropertiesPanel::PropertiesPanel(CommandLookup commands, ToolState* tools, QWidget* parent) : QWidget(parent), commands_(std::move(commands)), tools_(tools)
{
    setObjectName(QStringLiteral("propertiesPanel"));
    setStyleSheet(QStringLiteral("QComboBox { padding: 0px 2px 0px 4px; min-height: 18px; }"
                                 "QComboBox::drop-down { width: 16px; }"
                                 "QAbstractSpinBox { padding: 0px 14px 0px 4px; min-height: 18px; }"
                                 "QPushButton { padding: 1px 5px; }"));
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    auto* head = new QHBoxLayout;
    head_ = head;
    head->setContentsMargins(7, 3, 7, 3);
    head->setSpacing(5);
    head->addWidget(icon_ = new QLabel);
    head->addWidget(name_ = new QLabel, 1);
    name_->setObjectName(QStringLiteral("propertiesName"));
    name_->setTextFormat(Qt::PlainText);
    name_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    QFont bold = name_->font();
    bold.setBold(true);
    name_->setFont(bold);
    head->addWidget(kind_ = new QLabel);
    kind_->setObjectName(QStringLiteral("propertiesKind"));
    kind_->setTextFormat(Qt::PlainText);
    kind_->setStyleSheet(QStringLiteral("color: #b4b4b4;"));
    v->addLayout(head);
    scroll_ = new QScrollArea;
    scroll_->setWidgetResizable(true);
    scroll_->setFrameShape(QFrame::NoFrame);
    v->addWidget(scroll_, 1);
    rebuild();
}

void PropertiesPanel::setSession(Session* s, std::vector<int> components)
{
    session_ = s;
    components_ = std::move(components);
    rebuild();
}

void PropertiesPanel::refresh() { rebuild(); }

// Le rectangle des quatre champs, dans leur page : seule la partie que montre le panneau défilé compte
bool PropertiesPanel::overTransformFields(const QWidget* w, QPoint global) const
{
    QRect fields;
    const QWidget* page = nullptr;
    for (const char* name : {"width", "height", "x", "y"})
        if (const auto* f = field(QLatin1String(name)); f && f->isVisible()) {
            page = f->parentWidget();
            fields |= f->geometry();
        }
    if (!page || !w || (w != page && !page->isAncestorOf(w) && !w->isAncestorOf(page))) return false;
    const QPoint at = page->mapFromGlobal(global);
    return fields.adjusted(-1, -1, 1, 1).contains(at) && page->visibleRegion().contains(at);
}

bool PropertiesPanel::holdsTransformFields(const QWidget* w) const
{
    const QWidget* f = field(QStringLiteral("width"));
    return f && w && (w->isAncestorOf(f) || f->parentWidget()->isAncestorOf(w));
}

// Une transformation en cours (PhotoCraft) : L, H, X et Y se lisent sans se modifier
void PropertiesPanel::transformStateChanged()
{
    if (!session_) return;
    const img::Layer* l = shownLayer();
    if (!target_.components.empty()) {
        const bool locked = (target_.path == Session::kLayerPath && l && l->positionLocked()) || session_->isTransforming();
        for (const char* name : {"width", "height", "x", "y"})
            if (auto* f = field(QLatin1String(name))) f->setEnabled(!locked);
        return;
    }
    if (!l) return;
    for (const char* name : {"width", "height", "x", "y"})
        if (QDoubleSpinBox* f = field(QLatin1String(name))) f->setEnabled(!transformBox_ && !session_->isTransforming() && !l->positionLocked());
    if (auto* angle = field(QStringLiteral("transformAngle")))
        angle->setEnabled(!transformBox_ && !session_->isTransforming() && !l->positionLocked() && !l->pixelsLocked());
    if (auto* box = body_->findChild<QComboBox*>(QStringLiteral("propertiesSmartInterpolation")))
        box->parentWidget()->setEnabled(!session_->isTransforming() && img::canSetSmartInterpolation(*l));
}

std::vector<QRectF> PropertiesPanel::memberFrames(const Session& session)
{
    std::vector<QRectF> out;
    for (int i : session.transformMembers())
        if (const img::Rect b = session.limitedFrame(i).value_or(layerBox(session.doc().layer(i))); !b.empty()) out.emplace_back(b.x, b.y, b.w, b.h);
    return out;
}

void PropertiesPanel::setTransformBox(const std::optional<QRectF>& box)
{
    const bool was = std::exchange(transformBox_, box.has_value());
    if (!box) {
        if (was) rebuild();
        return;
    }
    if (target_.components.empty() && !target_.page) updateTransformFields(*box);
    transformStateChanged();
}

void PropertiesPanel::updateTransformFields(const QRectF& box)
{
    const std::pair<const char*, double> values[] = {{"width", box.width()}, {"height", box.height()}, {"x", box.x()}, {"y", box.y()}};
    for (const auto& [name, value] : values)
        if (auto* f = dynamic_cast<RulerField*>(field(QLatin1String(name))); f && f->pixels() != value) f->showPixels(value);
}

AdjustDialog* PropertiesPanel::adjustmentEditor() const { return editor_; }

QString PropertiesPanel::kind() const { return kind_->text(); }

QDoubleSpinBox* PropertiesPanel::field(const QString& name) const { return body_->findChild<QDoubleSpinBox*>(name); }

QVBoxLayout* PropertiesPanel::section(QVBoxLayout* v, const QString& title)
{
    auto* toggle = new QToolButton;
    toggle->setObjectName(QStringLiteral("propertiesSection"));
    toggle->setText(title);
    toggle->setAccessibleName(title);
    toggle->setAutoRaise(true);
    toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toggle->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    toggle->setStyleSheet(QStringLiteral("QToolButton { border: none; border-top: 1px solid palette(mid); padding: 1px 0; text-align: left; font-weight: bold; }"
                                         "QToolButton:hover { background: palette(alternate-base); }"));
    auto* content = new QWidget;
    auto* inner = new QVBoxLayout(content);
    inner->setContentsMargins(4, 1, 4, 4);
    inner->setSpacing(2);
    v->addWidget(toggle);
    v->addWidget(content);
    const auto expand = [toggle, content](bool open) {
        toggle->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
        content->setVisible(open);
    };
    expand(!collapsed_.contains(title));
    connect(toggle, &QToolButton::clicked, content, [this, expand, title] {
        if (!collapsed_.remove(title)) collapsed_.insert(title);
        expand(!collapsed_.contains(title));
    });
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
        b->setIconSize({16, 16});
        b->setFixedSize(21, 21);
        // Qt recopie aussi l'icône (parfois vide) de la commande à chaque changement d'état.
        // Garder celle du panneau pour que le libellé du menu ne vienne pas élargir la rangée.
        const QIcon panelIcon = icons::get(QLatin1String(icon));
        b->setIcon(panelIcon);
        connect(a, &QAction::changed, b, [b, panelIcon] { b->setIcon(panelIcon); });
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
    Session* s = session_;
    const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
    // Comme l'inspecteur de PhotoCraft, rattacher l'état du panneau au document, au calque et au masque ciblés.
    if (maskPage_ && (!l || !l->adjustment || l->uid != *maskPage_ || !s->hasMask())) maskPage_.reset();
    const bool vector = s && s->vectorMaskShown();
    const bool mask = !vector && l && s->hasMask() && s->editingMask() && (!l->adjustment || maskPage_) &&
                      !(l->fill && !l->shape && l->fill->kind == img::FillContent::Kind::Gradient);
    const bool multiple = s && s->doc().selectedLayers().size() > 1;
    // Une forme dynamique conserve ses champs propres. Les tracés de travail et enregistrés
    // se règlent même quand l'arrière-plan est le seul calque (PhotoCraft #13296).
    const int path = s && !components_.empty() ? s->editedPath() : -1;
    const bool live = path == Session::kLayerPath && l && l->shape && l->vmask && img::liveShape(*l->vmask);
    const auto bounds = path != -1 && !live ? componentBounds(s->pathAt(path), components_) : std::nullopt;
    const auto page = s && !mask && !vector && !s->editingMask() ? mixedPage(s->doc()) : std::nullopt;
    const bool combine = s && !mask && !vector && page != -1 && canCombine(s->doc());
    const Target target{s, l ? std::optional(l->uid) : std::nullopt, mask, vector, multiple, combine, page,
                        bounds ? path : -1, bounds ? components_ : std::vector<int>(), s ? s->doc().color.format.mode : img::ColorMode::Rgb};
    const bool same = s && target == target_;
    // Les commandes d'un calque de réglage restent tant que le calque a le réglage qu'elles y ont mis (leurs
    // propres états d'historique) ; sinon (Annuler, autre calque) elles sont refaites
    if (same && !bounds && editor_ && s == editorSession_) {
        if (l && l->adjustment && l->uid == editorUid_ && img::encodeAdjustment(*l->adjustment) == editor_->applied()) {
            if (!pagedAdjustment(*l->adjustment)) kind_->setText(QString::fromStdString(l->name));
            updateHeader();
            updateAdjustmentRow();
            return;
        }
    }
    if (same && refreshLayer_ && refreshLayer_()) {
        if (layerText_) refreshText(textEditing_);
        updateHeader();
        return;
    }
    if (same) {
        // Les sections spécialisées peuvent contenir le champ en cours de glissement. Le remplacer lui
        // ferait perdre les mouvements suivants et le relâchement. Une seule mise à jour suffit à la fin.
        if (auto* scrub = ValueScrub::current()) {
            if (!afterScrub_) afterScrub_ = connect(scrub, &ValueScrub::finished, this, &PropertiesPanel::refresh, Qt::SingleShotConnection);
            return;
        }
    }
    disconnect(afterScrub_);
    refreshLayer_ = {};
    rebuilding_ = true;
    if (editor_) {
        editor_->flush();
        l = s ? s->doc().activeLayer() : nullptr;
    }
    editor_ = nullptr;
    const bool selected = s && target_.session == s && target_.layer != target.layer; // un calque vient d'être choisi
    target_ = target;
    character_ = nullptr;
    dynamicFit_ = nullptr;
    paragraph_ = nullptr;
    layerText_.reset();
    // Préparer le contenu hors de la zone visible pour ne jamais y montrer une liste de sections vide.
    const QPoint offset = same ? QPoint(scroll_->horizontalScrollBar()->value(), scroll_->verticalScrollBar()->value()) : QPoint();
    body_ = new QWidget;
    auto* v = new QVBoxLayout(body_);
    v->setContentsMargins(5, 0, 5, 4);
    v->setSpacing(0);
    QString kindText, iconName;
    const bool tabsHeld = headTabs_ && headTabs_->hasFocus();
    if (headTabs_) { // un de leurs clics peut être en train d'émettre
        headTabs_->setObjectName(QString());
        headTabs_->hide();
        headTabs_->deleteLater();
        headTabs_ = nullptr;
    }
    if (combine) {
        auto* row = new QHBoxLayout;
        row->setSpacing(2);
        commandButton(row, "layer.combineShapes.unite", "square-plus");
        commandButton(row, "layer.combineShapes.subtractFrontShape", "square-minus");
        commandButton(row, "layer.combineShapes.intersectShapeAreas", "squares-intersect");
        commandButton(row, "layer.combineShapes.excludeOverlappingShapes", "squares-exclude");
        auto* merge = new QToolButton;
        merge->setObjectName(QStringLiteral("layer.combineShapes.mergeShapeComponents"));
        merge->setAutoRaise(true);
        merge->setIcon(icons::get(QStringLiteral("layers")));
        merge->setToolTip(tr("Fusionner les composants de forme"));
        merge->setEnabled(!s->isTransforming() && s->canCombineShapes(true));
        connect(merge, &QToolButton::clicked, this, &PropertiesPanel::mergeShapesRequested);
        row->addWidget(merge);
        row->addStretch();
        section(v, tr("Combiner les formes"))->addLayout(row);
    }
    if (bounds) transformSection(v, *bounds);
    if (page && *page >= 0) l = &s->doc().layer(*page);
    if (!s || page == -1) {
        kindText = tr("Aucune propriété");
    } else if (vector) {
        kindText = tr("Masques");
        iconName = QStringLiteral("square-dashed");
        vectorMaskSection(v);
    } else if (mask) {
        kindText = tr("Masques");
        iconName = QStringLiteral("square-dashed");
        maskBody(v);
    } else if (!l || l->background) {
        kindText = tr("Document");
        iconName = QStringLiteral("image");
        if (multiple) alignmentSection(v);
        documentBody(v);
    } else if (l->artboard) {
        kindText = tr("Plan de travail");
        iconName = QStringLiteral("frame");
        artboardBody(v);
    } else {
        if (l->adjustment && pagedAdjustment(*l->adjustment)) kindText = tr("Réglage"), iconName = adjustmentIcon(l->adjustment->kind);
        else if (l->adjustment) kindText = QString::fromStdString(l->name), iconName = adjustmentIcon(l->adjustment->kind);
        else if (l->shape) kindText = tr("Calque de forme"), iconName = QStringLiteral("vector-shape"); // PhotoCraft #10787
        else if (l->fill) kindText = tr("Calque de remplissage"), iconName = QStringLiteral("paint-bucket");
        else if (l->frame) kindText = tr("Cadre"), iconName = QStringLiteral("image");
        else if (l->group) kindText = tr("Groupe"), iconName = QStringLiteral("folder");
        else if (l->text) kindText = tr("Calque de texte"), iconName = QStringLiteral("type");
        else if (l->smart) kindText = !l->smart->linked() ? tr("Objet dynamique incorporé") : tr("Objet dynamique lié"), iconName = QStringLiteral("image");
        else kindText = tr("Calque de pixels"), iconName = QStringLiteral("image");
        layerBody(v);
    }
    if (headTabs_ && tabsHeld) headTabs_->setFocus();
    kind_->setText(kindText);
    updateHeader();
    icon_->setPixmap(iconName.isEmpty() ? QPixmap() : icons::get(iconName).pixmap(16, 16));
    v->addStretch(1);
    if (auto* old = scroll_->takeWidget()) old->deleteLater(); // un de ses champs peut encore être en train d'émettre
    scroll_->setWidget(body_);
    scroll_->horizontalScrollBar()->setValue(offset.x());
    scroll_->verticalScrollBar()->setValue(offset.y());
    rebuilding_ = false;
    // Sélection automatique du paramètre : choisir un calque Vibrance donne le clavier à son premier champ ; l'effet sur les autres
    // réglages n'est pas mesuré (PhotoCraft #19661)
    if (selected && isVisible() && editor_ && l && l->adjustment && l->adjustment->kind == img::Adjustment::Kind::Vibrance && autoSelectParameter())
        if (auto* first = editor_->findChild<QDoubleSpinBox*>(QStringLiteral("adjustTemperature"))) first->setFocus(Qt::OtherFocusReason), first->selectAll();
}

namespace {
const auto kAutoSelect = QStringLiteral("properties/autoSelectParameter");
const auto kLevelsClipping = QStringLiteral("properties/levelsClipping");
}
bool PropertiesPanel::levelsClipping() { return QSettings().value(kLevelsClipping, false).toBool(); }
void PropertiesPanel::setLevelsClipping(bool on) { QSettings().setValue(kLevelsClipping, on); }
bool PropertiesPanel::autoSelectParameter() { return QSettings().value(kAutoSelect, false).toBool(); }
void PropertiesPanel::setAutoSelectParameter(bool on) { QSettings().setValue(kAutoSelect, on); }

bool PropertiesPanel::pagedAdjustment(const img::Adjustment& a)
{
    return a.kind == img::Adjustment::Kind::Invert || a.kind == img::Adjustment::Kind::Posterize;
}

void PropertiesPanel::updateHeader()
{
    const img::Layer* l = target_.page == -1 ? nullptr : shownLayer();
    // Négatif et Isohélie : l'en-tête nomme le réglage, pas le calque (PhotoCraft #25888)
    const bool paged = l && l->adjustment && pagedAdjustment(*l->adjustment) && !target_.mask;
    const QString name = paged && l->adjustment->kind == img::Adjustment::Kind::Posterize ? tr("Isohélie")
                         : paged                                         ? tr("Négatif")
                         : l && !l->background && (!l->adjustment || target_.mask) ? QString::fromStdString(l->name)
                                                                         : QString();
    name_->setText(name);
    name_->setToolTip(name);
    name_->setVisible(!name.isEmpty());
    kind_->setSizePolicy(name.isEmpty() ? QSizePolicy::Expanding : QSizePolicy::Preferred, QSizePolicy::Preferred);
}

const img::Layer* PropertiesPanel::shownLayer() const
{
    if (!session_) return nullptr;
    const auto& d = session_->doc();
    return target_.page && *target_.page >= 0 && *target_.page < d.layerCount() ? &d.layer(*target_.page) : d.activeLayer();
}

void PropertiesPanel::onShownLayer(const std::function<void()>& edit)
{
    if (!session_) return;
    if (!target_.page) edit();
    else if (*target_.page >= 0) session_->withLayerAlone(*target_.page, edit);
}

void PropertiesPanel::showLayerMask(int layer, bool mask)
{
    if (!session_ || layer < 0 || layer >= session_->doc().layerCount()) return;
    const img::Layer& l = session_->doc().layer(layer);
    maskPage_ = mask && l.adjustment ? std::optional(l.uid) : std::nullopt;
    rebuild();
}

void PropertiesPanel::setRulerUnit(int unit)
{
    if (unit_ == unit) return;
    unit_ = unit;
    fieldUnits_ = {};
    refreshLayer_ = {};
    rebuild();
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
    sizes->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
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
        session_->setArtboardRect(session_->doc().active(), QRect(QPoint(r.x, r.y), size), false, sizes->itemText(i).toStdString());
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
            const img::ToolColor c = board.background == Background::Custom ? board.color : img::ToolColor(board.fill());
            const QColor start = c.a ? toolColor(c) : QColor(Qt::white);
            const auto picked = ColorPickerDialog::getColor(start, this, tr("Sélecteur de couleurs (couleur du fond du plan de travail)"), true);
            if (!current()) return;
            if (!picked.isValid()) {
                if (box) box->setCurrentIndex(int(board.background));
                return;
            }
            next.color = toToolColor(picked);
        }
        // Les propriétés ciblent le seul plan actif, même avec plusieurs plans sélectionnés.
        recorder::boardBackground(*session_, next, false);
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
        auto* w = new RulerField(QStringLiteral("canvasWidth"), unit_, d.width(), d.resolution, d.width(), 1, 300000);
        auto* h = new RulerField(QStringLiteral("canvasHeight"), unit_, d.height(), d.resolution, d.height(), 1, 300000);
        auto* link = new QToolButton;
        link->setObjectName(QStringLiteral("canvasLink"));
        link->setIcon(icons::get(QStringLiteral("link")));
        link->setToolTip(tr("Conserver les proportions"));
        link->setCheckable(true);
        link->setChecked(canvasLinked_);
        link->setAutoRaise(true);
        connect(link, &QToolButton::toggled, this, [this](bool on) { canvasLinked_ = on; });
        grid->addWidget(link, 0, 0, 2, 1);
        grid->addWidget(new QLabel(tr("L")), 0, 1);
        grid->addWidget(w, 0, 2);
        grid->addWidget(new QLabel(tr("H")), 1, 1);
        grid->addWidget(h, 1, 2);
        // Sans plan de travail l'origine est fixe.
        auto* x = new RulerField(QStringLiteral("canvasX"), unit_, d.width(), d.resolution, 0, -1e6, 1e6);
        auto* y = new RulerField(QStringLiteral("canvasY"), unit_, d.height(), d.resolution, 0, -1e6, 1e6);
        // Avec des plans de travail, les champs se lisent sans se changer (PhotoCraft #30118)
        const bool boards = std::ranges::any_of(d.layers(), [](const img::Layer& l) { return l.artboard.has_value(); });
        for (RulerField* f : {x, y}) f->setReadOnly(true), f->setEnabled(boards);
        grid->addWidget(new QLabel(tr("X")), 0, 3);
        grid->addWidget(x, 0, 4);
        grid->addWidget(new QLabel(tr("Y")), 1, 3);
        grid->addWidget(y, 1, 4);
        grid->setColumnStretch(2, 1);
        grid->setColumnStretch(4, 1);
        sec->addLayout(grid);
        const auto resize = [this](int nw, int nh) {
            if (!session_) return;
            const img::Document& doc = session_->doc();
            if (nw == doc.width() && nh == doc.height()) return;
            // Ancrée au centre (règle de PhotoCraft)
            emit canvasSizeRequested(QRect(-(nw - doc.width()) / 2, -(nh - doc.height()) / 2, nw, nh));
        };
        const auto change = [this, w, h, resize, ratio = double(d.width()) / d.height()](bool width) {
            if (rebuilding_) return;
            double nw = w->pixels(), nh = h->pixels();
            if (canvasLinked_) {
                if (width) nh = nw / ratio;
                else nw = nh * ratio;
            }
            const auto side = [](double px) { return int(std::lround(std::clamp(px, 1., 300000.))); };
            resize(side(nw), side(nh));
        };
        connect(w, &QDoubleSpinBox::editingFinished, this, [change] { change(true); });
        connect(h, &QDoubleSpinBox::editingFinished, this, [change] { change(false); });
        // Orientation : Portrait et Paysage échangent la largeur et la hauteur
        auto* row = new QHBoxLayout;
        const bool portrait = d.height() > d.width(), square = d.width() == d.height();
        for (int k = 0; k < 2; ++k) {
            auto* b = new QToolButton;
            b->setObjectName(k == 0 ? QStringLiteral("canvasPortrait") : QStringLiteral("canvasLandscape"));
            b->setIcon(icons::get(k == 0 ? QStringLiteral("rectangle-vertical") : QStringLiteral("rectangle-horizontal")));
            b->setToolTip(k == 0 ? tr("Passer la zone de travail en orientation portrait") : tr("Passer la zone de travail en orientation paysage"));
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
        row->addWidget(new QLabel(tr("Résolution : %1 pixels/pouce").arg(QLocale().toString(d.resolution, 'g', 6))));
        row->addStretch(1);
        sec->addLayout(row);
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
        depth->setToolTip(tr("Profondeur des couches du document"));
        form->addWidget(depth, 1, 1);
        form->addWidget(new QLabel(tr("Remplissage")), 2, 0);
        QComboBox* fill = combo({tr("Couleur d'arrière-plan")}, 0, {0});
        fill->setObjectName(QStringLiteral("canvasFill"));
        fill->setToolTip(tr("Couleur du calque d'arrière-plan du document"));
        fill->setEnabled(!d.hasBackground());
        for (auto* c : {mode, depth, fill}) c->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        form->addWidget(fill, 2, 1);
        form->setColumnStretch(1, 1);
        sec->addLayout(form);
    }
    {
        QVBoxLayout* sec = section(v, tr("Règles et grilles"));
        auto* row = new QHBoxLayout;
        commandButton(row, "view.rulers", "ruler");
        commandButton(row, "view.show.grid", "grid-2x2");
        commandButton(row, "view.show.pixelGrid", "grid-3x3");
        auto* units = new QComboBox;
        units->setObjectName(QStringLiteral("propertiesRulerUnit"));
        units->setToolTip(tr("Unités des règles"));
        units->addItems(Preferences::unitNames());
        units->setCurrentIndex(unit_);
        connect(units, &QComboBox::activated, this, &PropertiesPanel::rulerUnitRequested);
        row->addWidget(units, 1);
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
    const img::Rect b = transformBox(*s);
    if (b.empty()) return;
    nw = std::max(1.0, nw);
    nh = std::max(1.0, nh);
    if (linked_) {
        if (widthTyped) nh = std::max(1.0, nw * b.h / b.w);
        else nw = std::max(1.0, nh * b.w / b.h);
    }
    // Le cadre d'un calque de pixels est entier : moins d'un demi-pixel n'est rien. Une forme prend la taille tapée : tout ce
    // qui dépasse l'arrondi du champ, un demi du dernier chiffre montré, au moins une décimale, compte (PhotoCraft #25388)
    const bool path = l->shape && l->vmask && !l->vmask->inverted && s->transformMembers().empty();
    const auto least = [&](int which, double extent) {
        const int unit = fieldUnit(which);
        const double half = 0.5 * std::pow(10., -std::max(1, Preferences::unitDecimals(unit))) * Preferences::unitPixels(unit, extent, s->doc().resolution);
        return path ? std::min(half * 1.02, 0.5) : 0.5;
    };
    if (std::abs(nw - b.w) < least(0, s->doc().width()) && std::abs(nh - b.h) < least(1, s->doc().height())) return;
    // Mise à l'échelle depuis le coin haut gauche du contenu entier. Avec une sélection, seuls les pixels choisis d'un calque
    // de pixels la suivent, et la sélection avec eux ; texte, forme, objet dynamique et groupe se transforment entiers
    // (PhotoCraft). Une sélection à côté du contenu change seule
    if (!s->beginTransform(false, false, true)) return;
    const double sx = nw / b.w, sy = nh / b.h;
    const img::Affine m{sx, 0, 0, sy, b.x - sx * b.x, b.y - sy * b.y};
    s->endTransform(&m, interpolation, tr("Transformation"));
}

// Calque de réglage, comme dans Photoshop : ses commandes, puis la rangée du bas (écrêter, état précédent,
// valeurs par défaut, visibilité, supprimer ; règles de PhotoCraft, panels/adjustment_bottom_row.rs)
void PropertiesPanel::adjustmentBody(QVBoxLayout* v, int index)
{
    Session* s = session_;
    const img::Layer& l = s->doc().layer(index);
    if (!start_ || start_->first != l.uid) {
        start_ = std::make_pair(l.uid, *l.adjustment);
        resetTo_.reset();
    }
    const bool invert = l.adjustment->kind == img::Adjustment::Kind::Invert;
    const bool paged = pagedAdjustment(*l.adjustment);
    if (paged) {
        // Deux pages : le réglage et son masque (PhotoCraft)
        auto* tabs = new QTabBar;
        tabs->setObjectName(QStringLiteral("invertTabs"));
        tabs->setAccessibleName(invert ? tr("Propriétés du négatif") : tr("Propriétés de l'isohélie"));
        tabs->setDrawBase(false);
        tabs->setExpanding(false);
        if (invert) { // en icônes, dans la rangée du titre (PhotoCraft #25754)
            const std::pair<QString, QString> faces[] = {{QStringLiteral("sliders-horizontal"), tr("Réglage")}, {QStringLiteral("square-dashed"), tr("Masque")}};
            for (const auto& [icon, name] : faces) {
                const int i = tabs->addTab(icons::get(icon), QString());
                tabs->setTabToolTip(i, name);
                tabs->setAccessibleTabName(i, name);
            }
            tabs->setIconSize({16, 16});
            tabs->setStyleSheet(QStringLiteral("QTabBar::tab { width: 16px; padding: 3px 6px; margin: 0; }"));
            tabs->setUsesScrollButtons(false); // leur place élargirait la barre
        } else {
            tabs->addTab(tr("Réglage"));
            tabs->addTab(tr("Masque"));
        }
        const int tab = invertTab_ && invertTab_->first == l.uid ? invertTab_->second : 0;
        tabs->setCurrentIndex(tab);
        connect(tabs, &QTabBar::currentChanged, this, [this, uid = l.uid](int i) {
            invertTab_ = {uid, i};
            if (editor_) editor_->flush();
            editor_ = nullptr; // l'autre page prend sa place : les réglages ne sont pas gardés tels quels
            rebuild();
        });
        if (invert) {
            headTabs_ = tabs;
            head_->insertWidget(2, tabs);
        } else v->addWidget(tabs);
    }
    const bool maskTab = paged && invertTab_ && invertTab_->first == l.uid && invertTab_->second == 1;
    auto* host = new QWidget;
    host->setObjectName(QStringLiteral("adjustmentHost"));
    auto* hl = new QVBoxLayout(host);
    hl->setContentsMargins(0, 0, 0, 0);
    v->addWidget(host);
    if (maskTab) {
        if (!l.mask && l.vmask) vectorMaskSection(hl);
        else maskBody(hl);
    } else if (adjustmentEditor_) adjustmentEditor_(host, index);
    editor_ = host->findChild<AdjustDialog*>();
    editorSession_ = s;
    editorUid_ = l.uid;
    if (!editor_ && !maskTab) {
        auto* none = new QLabel(invert ? tr("Aucune option pour Négatif") : tr("Ce réglage n'a pas de paramètres."));
        none->setObjectName(QStringLiteral("adjustmentNote"));
        none->setAlignment(Qt::AlignCenter);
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
    connect(resetButton_, &QToolButton::clicked, this, &PropertiesPanel::resetAdjustment);
    eyeButton_ = button("adjustVisible", "eye", tr("Activer/Désactiver la visibilité du calque"));
    connect(eyeButton_, &QToolButton::clicked, this, [this] {
        const int i = session_ ? session_->doc().active() : -1;
        if (i >= 0) session_->setLayerVisible(i, !session_->doc().layer(i).visible);
    });
    row->addStretch(1);
    QToolButton* del = button("adjustDelete", "trash-2", tr("Supprimer ce calque de réglage"));
    connect(del, &QToolButton::clicked, this, [this] {
        // Même question que la corbeille du panneau Calques, qu'Alt évite (PhotoCraft #20725)
        const QPointer<QAction> a = commands_ ? commands_(QStringLiteral("layer.delete")) : nullptr;
        if (!a || !a->isEnabled() || !session_ || !session_->doc().activeLayer()) return;
        const QPointer<Session> owner(session_);
        const uint64_t uid = owner->doc().activeLayer()->uid;
        if (!(QGuiApplication::keyboardModifiers() & Qt::AltModifier) && !askDeleteLayers(this, owner->doc())) return;
        if (a && owner && owner == session_ && owner->doc().activeLayer() && owner->doc().activeLayer()->uid == uid) a->trigger();
    });
    v->addLayout(row);
    updateAdjustmentRow();
}

bool PropertiesPanel::adjustmentShown() const { return session_ && !maskPage_ && !session_->vectorMaskShown(); }

// Seuls ces réglages ont un menu mesuré. La page du masque garde ses propres commandes (PhotoCraft #19661, #25709, #25851, #25890).
bool PropertiesPanel::hasAdjustmentMenu() const
{
    const img::Layer* layer = session_ ? session_->doc().activeLayer() : nullptr;
    if (!layer || !layer->adjustment || !adjustmentShown()) return false;
    if (const auto k = layer->adjustment->kind; k == img::Adjustment::Kind::PhotoFilter || k == img::Adjustment::Kind::Vibrance || k == img::Adjustment::Kind::Levels) return true;
    const auto mode = session_->doc().color.format.mode;
    return layer->adjustment->kind == img::Adjustment::Kind::Posterize &&
           mode != img::ColorMode::Cmyk && mode != img::ColorMode::Lab && mode != img::ColorMode::Indexed;
}

static bool vibranceSet(const img::Adjustment& a)
{
    return a.kind == img::Adjustment::Kind::Vibrance && (a.vibrance != 0 || a.vibranceSaturation != 0 || a.temperature != 0 || a.tint != 0);
}

// Une des neuf valeurs de Balance des couleurs n'est pas nulle ; Conserver la luminosité, seul, ne compte pas (PhotoCraft #25609)
static bool balanceSet(const img::Adjustment& a)
{
    return std::ranges::any_of(a.balance, [](const auto& tone) { return std::ranges::any_of(tone, [](float v) { return v != 0; }); });
}

// Une Vibrance modifiée revient d'abord aux valeurs trouvées par le panneau, si l'une n'est pas nulle (PhotoCraft #28971)
const img::Adjustment* PropertiesPanel::openedVibrance() const
{
    const img::Layer* l = session_ ? session_->doc().activeLayer() : nullptr;
    if (!l || !l->adjustment || !start_ || start_->first != l->uid || !vibranceSet(*l->adjustment) || !vibranceSet(start_->second)) return nullptr;
    const img::Adjustment& a = start_->second;
    const bool finite = std::isfinite(a.vibrance) && std::isfinite(a.vibranceSaturation) && std::isfinite(a.temperature) && std::isfinite(a.tint);
    return finite && img::encodeAdjustment(a) != img::encodeAdjustment(*l->adjustment) ? &a : nullptr;
}

// Le bouton du bas et la commande Réinitialiser l'isohélie rendent les mêmes valeurs, en un état d'historique.
void PropertiesPanel::resetAdjustment()
{
    const int i = session_ ? session_->doc().active() : -1;
    if (i < 0 || !session_->doc().layer(i).adjustment) return;
    if (editor_) editor_->flush();
    if (const img::Adjustment* opened = openedVibrance()) {
        const bool join = editor_ && editor_->joinsStep(); // dans l'état de la modification
        const QString title = editor_ ? editor_->windowTitle() : QString::fromStdString(session_->doc().layer(i).name);
        session_->setLayerAdjustment(i, img::Adjustment(*opened));
        if (join) session_->amendLast();
        else session_->commit(tr("Modifier le calque %1").arg(title));
        AdjustDialog::recordAdjustment(session_->doc(), i);
        return;
    }
    resetToDefaults();
}

img::Adjustment PropertiesPanel::defaultsOf(const img::Adjustment& now) const
{
    using K = img::Adjustment::Kind;
    img::Adjustment def{.kind = now.kind};
    // Ces trois réglages gardent les encres du CMJN et les composantes du Lab (PhotoCraft #25709)
    if (now.kind == K::Levels || now.kind == K::Curves || now.kind == K::ChannelMixer) def.toneSpace = now.toneSpace;
    if (now.kind == img::Adjustment::Kind::GradientMap) {
        // En RVB 8 bits, les couleurs de premier plan et d'arrière-plan du moment ; ailleurs, le dégradé reste
        if (session_->doc().color.format == img::PixelFormat{}) {
            const auto colors = tools_->pairColors(ToolState::ColorPair::Pixels); // celles de l'image, même avec le masque pour cible
            img::setGradientMapColors(def, rgbFloats(colors[0]), rgbFloats(colors[1]));
        } else def.gradientStops = now.gradientStops;
    }
    if (now.kind == img::Adjustment::Kind::Grain || now.kind == img::Adjustment::Kind::CameraRaw) def.grainSeed = now.grainSeed;
    if (now.kind == img::Adjustment::Kind::PhotoFilter || now.kind == img::Adjustment::Kind::ColorBalance) def.preserveLuminosity = now.preserveLuminosity; // PhotoCraft #25850, #25609
    return def;
}

bool PropertiesPanel::atDefaults() const
{
    const img::Layer* l = session_ ? session_->doc().activeLayer() : nullptr;
    return !l || !l->adjustment || img::encodeAdjustment(defaultsOf(*l->adjustment)) == img::encodeAdjustment(*l->adjustment);
}

// Un calque Niveaux : ses préréglages, les options d'Auto et l'écrêtage, au menu du panneau (PhotoCraft #25709). Chaque ligne
// agit sur l'éditeur montré, comme le bouton du même nom.
void PropertiesPanel::fillLevelsMenu(QMenu& menu)
{
    const auto preset = [this, &menu](const QString& text, const char* name) {
        auto* source = editor_ ? editor_->findChild<QAction*>(QLatin1String(name)) : nullptr;
        QAction* a = menu.addAction(text);
        a->setEnabled(source && source->isEnabled());
        if (source) connect(a, &QAction::triggered, source, &QAction::trigger);
    };
    preset(tr("Enregistrer le paramètre prédéfini de niveaux…"), "levelsPresetSave");
    preset(tr("Charger le paramètre prédéfini de niveaux…"), "levelsPresetLoad");
    preset(tr("Supprimer le paramètre prédéfini actif"), "levelsPresetDelete");
    menu.addSeparator();
    auto* options = editor_ ? editor_->findChild<QPushButton*>(QStringLiteral("levelsAutoOptions")) : nullptr;
    QAction* automatic = menu.addAction(tr("Options automatiques…"));
    automatic->setEnabled(options && !options->isHidden());
    if (options) connect(automatic, &QAction::triggered, options, &QPushButton::click);
    QAction* clipping = menu.addAction(tr("Afficher l'écrêtage des points noir et blanc"), this, &PropertiesPanel::setLevelsClipping);
    clipping->setCheckable(true);
    clipping->setChecked(levelsClipping());
    menu.addSeparator();
    menu.addAction(tr("Réinitialiser les niveaux"), this, &PropertiesPanel::resetToDefaults)->setEnabled(!atDefaults());
}

// Réinitialiser la vibrance, au menu du panneau, y va directement (PhotoCraft #19661)
void PropertiesPanel::resetToDefaults()
{
    const int i = session_ ? session_->doc().active() : -1;
    if (i < 0 || !session_->doc().layer(i).adjustment) return;
    if (editor_) editor_->flush();
    const img::Adjustment& now = *session_->doc().layer(i).adjustment;
    const img::Adjustment def = defaultsOf(now);
    if (img::encodeAdjustment(def) == img::encodeAdjustment(now)) return;
    // Seuil et Isohélie se comparent ensuite à ces valeurs : les deux boutons se grisent (PhotoCraft #25889)
    if (now.kind == img::Adjustment::Kind::Threshold || now.kind == img::Adjustment::Kind::Posterize) resetTo_ = def;
    const QString title = editor_ ? editor_->windowTitle() : QString::fromStdString(session_->doc().layer(i).name);
    session_->setLayerAdjustment(i, def);
    session_->commit(tr("Modifier le calque %1").arg(title)); // l'historique refait les commandes
    AdjustDialog::recordAdjustment(session_->doc(), i);
}

void PropertiesPanel::restoreAdjustment()
{
    const img::Layer* l = session_ ? session_->doc().activeLayer() : nullptr;
    if (!l || !l->adjustment || !start_ || start_->first != l->uid) return;
    if (editor_) editor_->flush();
    const int i = session_->doc().active();
    if (img::encodeAdjustment(*session_->doc().layer(i).adjustment) == img::encodeAdjustment(start_->second)) return;
    const QString title = editor_ ? editor_->windowTitle() : QString::fromStdString(session_->doc().layer(i).name);
    session_->setLayerAdjustment(i, start_->second);
    session_->commit(tr("Modifier le calque %1").arg(title));
    AdjustDialog::recordAdjustment(session_->doc(), i);
}

void PropertiesPanel::updateAdjustmentRow()
{
    const img::Layer* l = session_ ? session_->doc().activeLayer() : nullptr;
    if (!l || !clipButton_) return;
    clipButton_->setChecked(l->clipped);
    // Textes de PhotoCraft (panels/adjustment_bottom_row.rs)
    clipButton_->setToolTip(l->clipped ? tr("Modifie seulement le calque du dessous. Cliquer pour modifier tous les calques du dessous.")
                                       : tr("Modifie tous les calques du dessous. Cliquer pour ne modifier que le calque du dessous."));
    const bool changed = start_ && l->adjustment && start_->first == l->uid &&
                         img::encodeAdjustment(*l->adjustment) != img::encodeAdjustment(resetTo_ ? *resetTo_ : start_->second);
    if (!previousButton_->isDown()) previousButton_->setEnabled(changed);
    img::Adjustment neutral;
    if (l->adjustment) {
        neutral.kind = l->adjustment->kind;
        neutral.grainSeed = l->adjustment->grainSeed;
    }
    // La valeur de départ d'une courbe de transfert de dégradé suit les couleurs du moment : toujours proposée en RVB 8 bits
    const bool swatches = l->adjustment && neutral.kind == img::Adjustment::Kind::GradientMap && session_->doc().color.format == img::PixelFormat{};
    resetButton_->setEnabled(swatches || (l->adjustment && img::encodeAdjustment(*l->adjustment) != img::encodeAdjustment(neutral)));
    if (l->adjustment && l->adjustment->kind == img::Adjustment::Kind::Vibrance) {
        // Utiliser l'ancienne version, seul, ne se réinitialise pas ; le nom et l'info-bulle disent ce que fait le clic
        resetButton_->setEnabled(vibranceSet(*l->adjustment));
        const bool opened = openedVibrance();
        resetButton_->setAccessibleName(opened ? tr("Rétablir les valeurs d'ouverture du réglage") : tr("Rétablir les valeurs par défaut du réglage"));
        resetButton_->setToolTip(opened ? tr("Rétablit les valeurs qu'avait le réglage quand le panneau l'a montré. Le clic suivant rétablit ses valeurs par défaut.")
                                        : tr("Rétablir les valeurs par défaut du réglage"));
    }
    if (l->adjustment && l->adjustment->kind == img::Adjustment::Kind::ColorBalance) {
        // Les valeurs du moment décident, même au premier affichage du calque (PhotoCraft #25609)
        const bool set = balanceSet(*l->adjustment);
        if (!previousButton_->isDown()) previousButton_->setEnabled(set);
        resetButton_->setEnabled(set);
    }
    eyeButton_->setIcon(icons::get(l->visible ? QStringLiteral("eye") : QStringLiteral("eye-off")));
}

void PropertiesPanel::layerBody(QVBoxLayout* v)
{
    Session* s = session_;
    const img::Document& d = s->doc();
    const int index = target_.page.value_or(d.active());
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
        // Sans choix enregistré, la liste montre avec quoi l'objet a été dessiné, mais le choisir crée bien un état.
        // Les variantes du bicubique viennent des Préférences : elles s'y lisent sans pouvoir s'y choisir (PhotoCraft #28339).
        const img::Resample sampling = l.smart->sampling();
        method->setPlaceholderText(sampling == img::Resample::BicubicSmoother    ? tr("Bicubique plus lisse")
                                   : sampling == img::Resample::BicubicSharper   ? tr("Bicubique plus net")
                                   : sampling == img::Resample::BicubicAutomatic ? tr("Bicubique automatique")
                                                                                 : method->itemText(method->findData(static_cast<int>(sampling))));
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
    if (const int frame = img::frameOf(d, index); frame >= 0) {
        frameSection(v, frame);
        if (l.frame) return; // le cadre a déjà ses propres dimensions et son contour
    }
    const img::Rect b = target_.page ? layerBox(l) : transformBox(*s);
    if (target_.components.empty() && !b.empty()) transformSection(v, QRectF(b.x, b.y, b.w, b.h));
    const bool gradient = l.fill && !l.shape && l.fill->kind == img::FillContent::Kind::Gradient;
    if (!gradient) alignmentSection(v);
    if (l.text) textSections(v);
    if (l.shape && l.fill) shapeAppearance(v, index);
    if (l.shape && l.vmask && img::liveShape(*l.vmask)) liveShapeSection(v, index);
    vectorMaskSection(v);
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
                   {"type.detachFromPath", QT_TR_NOOP("Libérer le texte du tracé")},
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
    else if (!img::isVideo(l)) // un calque vidéo n'en a pas (PhotoCraft #23448)
        actions = {{"layer.removeBackground", QT_TR_NOOP("Supprimer l'arrière-plan")}, {"select.subject", QT_TR_NOOP("Sélectionner le sujet")}};
    QuickActions* quick = nullptr;
    std::vector<std::pair<QPointer<QAction>, bool>> availability;
    for (const Quick& q : actions)
        if (QAction* a = commands_ ? commands_(QLatin1String(q.id)) : nullptr) {
            const bool removes = QLatin1String(q.id) == QLatin1String("layer.removeBackground");
            availability.emplace_back(a, a->isEnabled());
            // Pas proposé sous le Tout verrouiller du calque lui-même ; celui de son groupe le laisse (PhotoCraft #23448)
            if (!a->isEnabled() || (removes && (l.locks & img::LockAll))) continue;
            if (!quick) {
                quick = new QuickActions;
                section(v, tr("Actions rapides"))->addWidget(quick);
            }
            quick->add(a, q.id, tr(q.label));
        }
    // Pendant un glissement, conserver les widgets, le focus et le défilement tant que les sections restent identiques.
    if (const auto page = layerPage(*s); page != LayerPage::Other && target_.components.empty() && !target_.page) {
        refreshLayer_ = [this, page, lockAll = l.locks & img::LockAll, empty = b.empty(), extent = d.bounds(), dpi = d.resolution, availability = std::move(availability)] {
            if (layerPage(*session_) != page || (session_->doc().activeLayer()->locks & img::LockAll) != lockAll) return false;
            if ((unit_ != 0 || fieldUnits_ != decltype(fieldUnits_){}) && (session_->doc().bounds() != extent || session_->doc().resolution != dpi)) return false;
            for (const auto& [action, enabled] : availability)
                if (!action || action->isEnabled() != enabled) return false;
            const img::Rect box = transformBox(*session_);
            if (box.empty() != empty) return false;
            if (!empty && !transformBox_) updateTransformFields(QRectF(box.x, box.y, box.w, box.h));
            transformStateChanged();
            return true;
        };
    }
}

void PropertiesPanel::transformSection(QVBoxLayout* v, const QRectF& b)
{
    Session* s = session_;
    const auto& d = s->doc();
    const auto* l = shownLayer();
    const bool components = !target_.components.empty();
    const bool several = target_.multiple && !target_.page;
    QVBoxLayout* sec = section(v, tr("Transformer"));
    auto* grid = new QGridLayout;
    const img::LiveShape* live = !components && l && l->shape && l->vmask ? img::liveShape(*l->vmask) : nullptr;
    const auto lineFrame = live ? img::lineFrameSize(*live) : std::nullopt;
    auto* w = new RulerField(QStringLiteral("width"), fieldUnit(0), d.width(), d.resolution, b.width(), components ? 0 : 1, 1e6);
    auto* h = new RulerField(QStringLiteral("height"), fieldUnit(1), d.height(), d.resolution, b.height(), components ? 0 : 1, 1e6);
    auto* x = new RulerField(QStringLiteral("x"), fieldUnit(2), d.width(), d.resolution, b.x(), -1e6, 1e6);
    auto* y = new RulerField(QStringLiteral("y"), fieldUnit(3), d.height(), d.resolution, b.y(), -1e6, 1e6);
    // Clic droit : l'unité du champ ; aucun menu pendant une transformation
    for (int which = 0; RulerField* f : {w, h, x, y}) {
        f->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(f, &QWidget::customContextMenuRequested, this, [this, f, which](QPoint at) {
            if (!session_ || session_->isTransforming()) return;
            auto* menu = new QMenu(this);
            menu->setObjectName(QStringLiteral("propertiesFieldUnits"));
            menu->setAttribute(Qt::WA_DeleteOnClose);
            for (int unit = 0; unit < 6; ++unit) { // le pourcentage n'y est pas
                QAction* a = menu->addAction(Preferences::unitNames().at(unit));
                a->setCheckable(true);
                a->setChecked(unit == fieldUnit(which));
                connect(a, &QAction::triggered, this, [this, which, unit] {
                    fieldUnits_[static_cast<size_t>(which)] = unit;
                    refreshLayer_ = {};
                    rebuild();
                }, Qt::QueuedConnection);
            }
            menu->popup(f->mapToGlobal(at));
        });
        ++which;
    }
    auto* link = new QToolButton;
    link->setObjectName(QStringLiteral("transformLink"));
    link->setIcon(icons::get(QStringLiteral("link")));
    link->setToolTip(tr("Conserver les proportions"));
    link->setCheckable(true);
    link->setChecked(linked_);
    link->setAutoRaise(true);
    connect(link, &QToolButton::toggled, this, [this](bool on) { linked_ = on; });
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(4, 1);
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
    if (components) {
        int i = 0;
        for (RulerField* field : {w, h, x, y}) {
            connect(field, &QDoubleSpinBox::editingFinished, this, [this, page = body_, field, which = i++] {
                if (!rebuilding_ && page == body_ && field->isEnabled()) transformComponents(which, field->pixels());
            });
        }
        transformStateChanged();
        return;
    }
    const bool locked = l->positionLocked() || s->isTransforming();
    for (QDoubleSpinBox* f : {w, h, x, y}) f->setEnabled(!locked);
    if (lineFrame && !several) {
        // Trait dynamique (PhotoCraft #13265) : L sa longueur, H son épaisseur, à deux décimales et sans lien ;
        // l'angle, en lecture seule, puis Symétrie axe horizontal et axe vertical
        for (QDoubleSpinBox* f : {w, h}) {
            f->setDecimals(std::max(2, f->decimals()));
            f->setMinimum(0.01);
        }
        {
            const QSignalBlocker bw(w), bh(h);
            w->showPixels(lineFrame->first);
            h->showPixels(lineFrame->second);
        }
        const QSignalBlocker blockLink(link);
        link->setChecked(false);
        link->setEnabled(false);
    }
    // Les dimensions couvrent la sélection, mais l'angle et les symétries concernent le trait actif.
    if (lineFrame) {
        auto* angle = new QDoubleSpinBox;
        angle->setObjectName(QStringLiteral("transformAngle"));
        angle->setRange(-180, 180);
        angle->setDecimals(2);
        angle->setSuffix(QStringLiteral(" °"));
        angle->setKeyboardTracking(false);
        angle->setValue(img::lineAngle(*live));
        angle->setToolTip(tr("Angle"));
        angle->setAccessibleName(angle->toolTip());
        angle->setEnabled(!transformBox_ && !s->isTransforming() && !l->positionLocked() && !l->pixelsLocked());
        connect(angle, &QDoubleSpinBox::editingFinished, this, [this, angle, uid = l->uid] {
            Session* ss = session_;
            if (!ss || transformBox_ || ss->isTransforming()) return;
            const auto* layer = shownLayer();
            if (!layer || layer->uid != uid || layer->positionLocked() || layer->pixelsLocked() || !layer->vmask) return;
            const auto* line = img::liveShape(*layer->vmask);
            const auto frame = line ? img::lineFrameSize(*line) : std::nullopt;
            // Une simple prise de focus ne doit pas arrondir la direction aux deux décimales du champ.
            if (!frame || std::abs(std::remainder(angle->value() - img::lineAngle(*line), 360.0)) <= 0.005000001) return;
            img::LiveShape next = *line;
            const double a = angle->value() * std::numbers::pi / 180;
            const double dir[] = {std::cos(a), std::sin(a)};
            for (int k = 0; k < 2; ++k) {
                const double centre = (line->from[k] + line->to[k]) / 2;
                const double half = std::abs(dir[k]) < 1e-12 ? 0 : dir[k] * frame->first / 2;
                next.from[k] = centre - half;
                next.to[k] = centre + half;
            }
            ss->editLiveShape(target_.page.value_or(ss->doc().active()), next);
        });
        grid->addWidget(new QLabel(tr("Angle")), 2, 0);
        grid->addWidget(angle, 2, 1);
        auto* flips = new QHBoxLayout;
        // Les actions du menu Édition retournent toute la sélection. Ces boutons désignent le trait affiché.
        const bool canFlip = target_.page ? !s->isTransforming() && !l->positionLocked() && !l->pixelsLocked() : s->canFlipLine();
        const auto addFlip = [&](img::Turn turn, const QString& id, const QString& icon, const QString& label) {
            auto* button = new QToolButton;
            button->setObjectName(id);
            button->setAutoRaise(true);
            button->setIcon(icons::get(icon));
            button->setToolTip(label);
            button->setAccessibleName(label);
            button->setEnabled(canFlip);
            connect(button, &QToolButton::clicked, this, [this, uid = l->uid, turn] {
                if (const auto* shown = shownLayer(); shown && shown->uid == uid) onShownLayer([this, turn] { session_->flipLine(turn); });
            });
            flips->addWidget(button);
        };
        addFlip(img::Turn::FlipHorizontal, QStringLiteral("edit.transform.flipHorizontal"), QStringLiteral("flip-horizontal-2"), tr("Symétrie axe horizontal"));
        addFlip(img::Turn::FlipVertical, QStringLiteral("edit.transform.flipVertical"), QStringLiteral("flip-vertical-2"), tr("Symétrie axe vertical"));
        flips->addStretch(1);
        grid->addLayout(flips, 2, 3, 1, 2);
    }
    if (lineFrame && !several) {
        const int index = target_.page.value_or(d.active());
        const auto resize = [this, w, h, index] {
            Session* ss = session_;
            if (!ss || index >= ss->doc().layerCount()) return;
            const QString refusal = ss->lineSizeRefusal(index, w->pixels(), h->pixels());
            if (ss->resizeLine(index, w->pixels(), h->pixels()) || refusal.isEmpty()) return;
            emit message(refusal);
            QMetaObject::invokeMethod(this, [this] { rebuild(); }, Qt::QueuedConnection); // les champs reprennent la taille gardée
        };
        connect(w, &QDoubleSpinBox::editingFinished, this, resize);
        connect(h, &QDoubleSpinBox::editingFinished, this, resize);
    } else {
        connect(w, &QDoubleSpinBox::editingFinished, this, [this, w, h] {
            onShownLayer([this, nw = w->pixels(), nh = h->pixels()] { applyTransform(nw, nh, true); });
        });
        connect(h, &QDoubleSpinBox::editingFinished, this, [this, w, h] {
            onShownLayer([this, nw = w->pixels(), nh = h->pixels()] { applyTransform(nw, nh, false); });
        });
    }
    const auto move = [this, x, y] {
        Session* ss = session_;
        const auto* layer = shownLayer();
        if (!ss || ss->isTransforming() || !layer) return;
        const img::Rect now = target_.page ? layerBox(*layer) : transformBox(*ss);
        const int dx = static_cast<int>(std::lround(x->pixels())) - now.x, dy = static_cast<int>(std::lround(y->pixels())) - now.y;
        if (dx == 0 && dy == 0) return;
        onShownLayer([ss, dx, dy] {
            const img::Layer* moved = ss->doc().activeLayer();
            const bool object = moved && moved->smart && !ss->wrapMoves();
            ss->moveActiveLayerBy(dx, dy);
            ss->commit(object ? tr("Transformation manuelle") : tr("Déplacer")); // PhotoCraft #31368
        });
    };
    connect(x, &QDoubleSpinBox::editingFinished, this, move);
    connect(y, &QDoubleSpinBox::editingFinished, this, move);
}

void PropertiesPanel::transformComponents(int field, double value)
{
    Session* s = session_;
    if (!s || s->isTransforming() || s->editedPath() != target_.path) return;
    auto* path = s->pathAt(target_.path);
    const auto box = componentBounds(path, target_.components);
    if (!box) return;
    const double x = box->x(), y = box->y(), w = box->width(), h = box->height();
    if ((field == 0 && w == 0) || (field == 1 && h == 0)) {
        if (value != 0) {
            QStatusTipEvent message(tr("Impossible de redimensionner les composants sélectionnés sur un axe de taille nulle."));
            QApplication::sendEvent(this, &message);
            updateTransformFields(*box);
        }
        return;
    }
    double sx = 1, sy = 1, dx = 0, dy = 0;
    if (field == 0) {
        sx = std::max(1., value) / w;
        if (linked_) sy = sx;
    } else if (field == 1) {
        sy = std::max(1., value) / h;
        if (linked_) sx = sy;
    } else if (field == 2) dx = value - x;
    else if (field == 3) dy = value - y;
    if (sx == 1 && sy == 1 && dx == 0 && dy == 0) {
        updateTransformFields(*box);
        return;
    }
    for (int id : target_.components)
        for (auto& k : path->subpaths[id].knots)
            for (auto* p : {&k.anchor, &k.in, &k.out}) {
                p->x = x + (p->x - x) * sx + dx;
                p->y = y + (p->y - y) * sy + dy;
            }
    s->pathEdited(tr("Transformation"));
}

void PropertiesPanel::alignmentSection(QVBoxLayout* v)
{
    const char* keys[] = {"topEdges", "verticalCenters", "bottomEdges", "leftEdges", "horizontalCenters", "rightEdges", "horizontally", "vertically"};
    const char* alignIcons[] = {"align-start-horizontal", "align-center-horizontal", "align-end-horizontal",
                                "align-start-vertical", "align-center-vertical", "align-end-vertical"};
    const char* distIcons[] = {"align-vertical-distribute-start", "align-vertical-distribute-center", "align-vertical-distribute-end",
                               "align-horizontal-distribute-start", "align-horizontal-distribute-center", "align-horizontal-distribute-end",
                               "align-horizontal-space-between", "align-vertical-space-between"};
    auto* row = new QHBoxLayout;
    row->setSpacing(0);
    // Les alignements suivent Aligner sur, contrairement aux commandes du menu Calque (PhotoCraft #10337)
    alignButtons_.clear();
    for (int i = 0; i < 6; ++i) {
        const QString id = QStringLiteral("layer.align.") + QLatin1String(keys[i]);
        const QAction* a = commands_ ? commands_(id) : nullptr;
        if (!a) continue;
        auto* b = new QToolButton;
        b->setObjectName(id);
        b->setIcon(icons::get(QLatin1String(alignIcons[i])));
        b->setToolTip(a->toolTip());
        b->setIconSize({16, 16});
        b->setFixedSize(21, 21);
        b->setAutoRaise(true);
        connect(b, &QToolButton::clicked, this, [this, i] { emit alignRequested(i); });
        alignButtons_ << b;
        row->addWidget(b);
    }
    auto* line = new QFrame;
    line->setFrameShape(QFrame::VLine);
    row->addSpacing(3);
    row->addWidget(line);
    row->addSpacing(3);
    for (int i = 0; i < 6; ++i) commandButton(row, (QByteArray("layer.distribute.") + keys[i]).constData(), distIcons[i]);
    row->addStretch();
    auto* body = section(v, tr("Aligner et répartir"));
    body->addLayout(row);
    auto* toRow = new QHBoxLayout;
    toRow->addWidget(new QLabel(tr("Aligner sur :")));
    alignTo_ = new QComboBox;
    alignTo_->setObjectName(QStringLiteral("propertiesAlignTo"));
    alignTo_->addItems({tr("Sélection"), tr("Canevas")});
    connect(alignTo_, &QComboBox::currentIndexChanged, this, [this](int i) {
        tools_->move.alignToCanvas = i == 1;
        emit alignToChanged();
    });
    toRow->addWidget(alignTo_);
    toRow->addStretch();
    // La rangée du dessus est pleine à la largeur habituelle du panneau
    for (int i = 6; i < 8; ++i) commandButton(toRow, (QByteArray("layer.distribute.") + keys[i]).constData(), distIcons[i]);
    body->addLayout(toRow);
    setAlignState(alignState_.first, alignState_.second);
}

void PropertiesPanel::setAlignState(bool align, bool boards)
{
    alignState_ = {align, boards};
    for (QToolButton* b : std::as_const(alignButtons_))
        if (b) b->setEnabled(align);
    if (!alignTo_) return;
    const QSignalBlocker block(alignTo_);
    alignTo_->setCurrentIndex(tools_->move.alignToCanvas ? 1 : 0);
    alignTo_->setEnabled(!boards);
}

void PropertiesPanel::textSections(QVBoxLayout* v)
{
    // Les mêmes commandes et la même sélection que les panneaux indépendants de PhotoCraft.
    // Le brouillon du Masque de texte reste propre à l'outil. Les propriétés portent toujours sur
    // le calque qui est resté actif (PhotoCraft #12078), même pendant la saisie de ce masque.
    if (ToolState::typeMaskTool(tools_->tool)) layerText_ = std::make_shared<ToolState>();
    auto* state = layerText_ ? layerText_.get() : tools_;
    const auto change = [this, page = body_, layer = layerText_] {
        if (page != body_ || rebuilding_) return;
        if (!layer) {
            emit textChanged();
            return;
        }
        if (!session_ || session_->isTransforming()) return;
        if (!applyLayerTextOptions(*layer, *session_, {})) emit message(tr("Impossible de modifier le texte : le calque est verrouillé."));
        refreshText(textEditing_);
    };
    character_ = new CharacterPanel(state, nullptr, true);
    section(v, tr("Caractère"))->addWidget(character_);
    connect(character_, &CharacterPanel::changed, this, change);
    connect(character_, &CharacterPanel::familyHovered, this, &PropertiesPanel::familyHovered);
    connect(character_, &CharacterPanel::textColorTried, this, &PropertiesPanel::textColorTried);
    connect(character_, &CharacterPanel::orientationRequested, this, &PropertiesPanel::orientationRequested);
    character_->bindJapaneseFeatures(commands_(QStringLiteral("type.openType.proportionalMetrics")), commands_(QStringLiteral("type.openType.kana")),
                                     commands_(QStringLiteral("type.openType.romanItalics")));
    paragraph_ = new ParagraphPanel(state, nullptr, true);
    section(v, tr("Paragraphe"))->addWidget(paragraph_);
    connect(paragraph_, &ParagraphPanel::changed, this, change);

    // Texte dynamique (PhotoCraft #16203) : les espacements ne concernent que la disposition Bloc
    QVBoxLayout* dynamic = section(v, tr("Texte dynamique"));
    dynamicFit_ = new QCheckBox(tr("Ajustement dynamique"));
    dynamicFit_->setObjectName(QStringLiteral("dynamicTextFit"));
    connect(dynamicFit_, &QCheckBox::clicked, this, &PropertiesPanel::dynamicTextSwitched);
    dynamic->addWidget(dynamicFit_);
    dynamicSpacing_ = new QWidget;
    auto* fields = new QFormLayout(dynamicSpacing_);
    fields->setContentsMargins(0, 0, 0, 0);
    for (const bool words : {true, false}) {
        auto* f = dynamicFields_[words ? 0 : 1] = new QDoubleSpinBox;
        f->setObjectName(words ? QStringLiteral("dynamicTextWords") : QStringLiteral("dynamicTextLines"));
        f->setDecimals(0);
        f->setRange(0, 100 * (words ? img::DynamicText::kMaxWord : img::DynamicText::kMaxLine));
        f->setSuffix(tr(" %"));
        f->setKeyboardTracking(false);
        connect(f, &QDoubleSpinBox::valueChanged, this, [this, words, page = body_](double value) {
            if (page == body_ && !rebuilding_) emit dynamicSpacingChanged(words, value / 100);
        });
        fields->addRow(words ? tr("Espacement des mots") : tr("Interligne"), f);
    }
    dynamic->addWidget(dynamicSpacing_);
    showDynamicText();

    auto* row = new QHBoxLayout;
    row->addWidget(new QLabel(QStringLiteral("<i>a</i>a")));
    row->addWidget(character_->antialiasBox(), 1);
    for (const auto& id : {QStringLiteral("type.orientation.horizontal"), QStringLiteral("type.orientation.vertical")}) {
        auto* b = new QToolButton;
        b->setObjectName(id);
        b->setDefaultAction(commands_(id));
        b->setToolButtonStyle(Qt::ToolButtonTextOnly);
        b->setAutoRaise(true);
        row->addWidget(b);
    }
    section(v, tr("Options de texte"))->addLayout(row);
    refreshText(textEditing_);
}

void PropertiesPanel::refreshText(bool editing)
{
    textEditing_ = editing;
    const auto* l = session_ ? session_->doc().activeLayer() : nullptr;
    if (!character_ || !l || !l->text) return;
    if (bool(layerText_) != ToolState::typeMaskTool(tools_->tool)) {
        refreshLayer_ = {};
        rebuild();
        return;
    }
    if (layerText_) {
        layerText_->textUnits = tools_->textUnits;
        layerText_->textDefault = tools_->textDefault;
        showLayerTextOptions(*layerText_, session_->doc());
    }
    character_->setTarget(true, editing && !layerText_, l->text->vertical);
    character_->refresh();
    paragraph_->setTarget(!l->text->box, l->text->vertical);
    paragraph_->refresh();
}

void PropertiesPanel::setDynamicText(const img::TextContent* t, bool enabled)
{
    dynamic_ = t ? t->dynamic : std::nullopt;
    dynamicEnabled_ = enabled;
    showDynamicText();
}

void PropertiesPanel::showDynamicText()
{
    if (!dynamicFit_) return;
    dynamicFit_->setChecked(dynamic_.has_value());
    dynamicFit_->setEnabled(dynamicEnabled_);
    const bool block = dynamic_ && dynamic_->layout == img::DynamicText::Layout::Block;
    dynamicSpacing_->setVisible(block);
    dynamicSpacing_->setEnabled(dynamicEnabled_);
    for (int i = 0; block && i < 2; ++i) {
        const QSignalBlocker quiet(dynamicFields_[i]);
        dynamicFields_[i]->setValue(100 * (i ? dynamic_->lineSpacing : dynamic_->wordSpacing));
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
    auto* grid = new QGridLayout;
    QDoubleSpinBox* f[4] = {lengthField(QStringLiteral("frameWidth"), (*cb)[2] - (*cb)[0], !locked), lengthField(QStringLiteral("frameHeight"), (*cb)[3] - (*cb)[1], !locked),
                            lengthField(QStringLiteral("frameX"), (*cb)[0], !locked), lengthField(QStringLiteral("frameY"), (*cb)[1], !locked)};
    f[0]->setToolTip(tr("Définir la largeur du cadre"));
    f[1]->setToolTip(tr("Définir la hauteur du cadre"));
    f[2]->setToolTip(tr("Définir la position horizontale du cadre"));
    f[3]->setToolTip(tr("Définir la position verticale du cadre"));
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
    const auto& stroke = d.layer(frame).stroke;
    auto* row = new QHBoxLayout;
    auto* on = new QCheckBox(tr("Contour"));
    on->setObjectName(QStringLiteral("frameStrokeEnabled"));
    on->setChecked(stroke.has_value());
    on->setEnabled(!locked);
    row->addWidget(on);
    const auto set = [this, frame, uid = d.layer(frame).uid](std::optional<img::ShapeStroke> st) {
        if (!session_ || frame >= session_->doc().layerCount() || session_->doc().layer(frame).uid != uid || img::frameLocked(session_->doc(), frame)) return;
        session_->setFrameStroke(frame, std::move(st));
    };
    connect(on, &QCheckBox::clicked, this, [set](bool checked) { set(checked ? std::optional(img::ShapeStroke{}) : std::nullopt); });
    if (stroke) {
        const QColor c = QColor::fromRgbF(stroke->color[0], stroke->color[1], stroke->color[2]);
        auto* color = new QToolButton;
        color->setObjectName(QStringLiteral("frameStrokeColor"));
        color->setToolTip(tr("Couleur du contour"));
        color->setFixedSize(24, 18);
        color->setStyleSheet(QStringLiteral("QToolButton { background: %1; border: 1px solid #888; }").arg(c.name()));
        color->setEnabled(!locked);
        connect(color, &QToolButton::clicked, this, [this, set, c, st = *stroke]() mutable {
            const auto picked = ColorPickerDialog::getColor(c, this, tr("Sélecteur de couleurs (couleur du contour)"));
            if (!picked.isValid()) return;
            st.paint.reset();
            st.color = {float(picked.redF()), float(picked.greenF()), float(picked.blueF())};
            set(st);
        });
        row->addWidget(color);
        auto* width = new QDoubleSpinBox;
        width->setObjectName(QStringLiteral("frameStrokeWidth"));
        width->setToolTip(tr("Définir l'épaisseur du contour du cadre"));
        width->setRange(0, 288);
        width->setSuffix(tr(" px"));
        width->setKeyboardTracking(false);
        width->setValue(stroke->width);
        width->setEnabled(!locked);
        width->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        connect(width, &QDoubleSpinBox::valueChanged, this, [set, st = *stroke](double value) mutable {
            st.width = float(value);
            set(st);
        });
        row->addWidget(width, 1);
        auto* align = new QComboBox;
        align->setObjectName(QStringLiteral("frameStrokeAlign"));
        align->addItems({tr("Intérieur"), tr("Centre"), tr("Extérieur")});
        align->setCurrentIndex(int(stroke->align));
        align->setEnabled(!locked);
        connect(align, &QComboBox::activated, this, [set, st = *stroke](int i) mutable {
            st.align = static_cast<img::StrokeAlign>(i);
            set(st);
        });
        row->addWidget(align);
    }
    sec->addLayout(row);
    sec->addWidget(target);
    commandButton(sec, "file.placeEmbedded", nullptr, filled ? tr("Remplacer l'image…") : tr("Importer une image…"));
    if (!filled) return;
    const std::pair<img::FrameFit, QString> fits[] = {{img::FrameFit::Fill, tr("Remplir le cadre proportionnellement")},
                                                      {img::FrameFit::FrameToContent, tr("Adapter le cadre au contenu")},
                                                      {img::FrameFit::Center, tr("Centrer le contenu dans le cadre")}};
    for (const auto& [how, label] : fits) {
        auto* b = new QPushButton(label);
        b->setObjectName(QStringLiteral("frameFit%1").arg(int(how)));
        b->setEnabled(!locked);
        connect(b, &QPushButton::clicked, this, [this, frame, how = how] { session_->fitFrame(frame, how, interpolation); });
        sec->addWidget(b);
    }
}

// Aspect d'un calque de forme, comme Photoshop : Fond (couleur, dégradé ou aucun), Contour (couleur, dégradé, motif ou aucun, épaisseur), puis le
// type de trait, l'alignement, les extrémités et les angles. Chaque changement : un état « Modifier le calque de forme »
void PropertiesPanel::shapeAppearance(QVBoxLayout* v, int index)
{
    Session* s = session_;
    const img::Layer& l = s->doc().layer(index);
    QVBoxLayout* sec = section(v, tr("Aspect"));
    sec->parentWidget()->setEnabled(!l.pixelsLocked() && !s->isTransforming());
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
    // Fond : couleur, dégradé ou aucun
    auto* fill = new QToolButton;
    fill->setObjectName(QStringLiteral("shapeFillColor"));
    fill->setToolTip(tr("Définir le type de fond de la forme"));
    const bool solid = l.fill->kind == img::FillContent::Kind::Solid;
    swatch(fill, solid ? std::optional(rgb(l.fill->color)) : std::nullopt);
    setupShapeFillMenu(fill, this, s, index, tools_, QStringLiteral("shapeFill"));
    row->addWidget(fill);
    // Contour : sa peinture et son épaisseur
    auto* stroke = new QToolButton;
    stroke->setObjectName(QStringLiteral("shapeStrokeColor"));
    stroke->setToolTip(tr("Définir le type de contour de la forme"));
    swatch(stroke, l.stroke ? std::optional(rgb(l.stroke->color)) : std::nullopt);
    setupShapeStrokeMenu(stroke, this, s, index, tools_, QStringLiteral("shapeStroke"));
    const auto current = [this, index]() -> std::optional<img::ShapeStroke> {
        Session* ss = session_;
        if (!ss || index >= ss->doc().layerCount()) return std::nullopt;
        return ss->doc().layer(index).stroke;
    };
    const auto set = [this, index](std::optional<img::ShapeStroke> st) {
        if (Session* ss = session_; ss && index < ss->doc().layerCount()) ss->setShapeStroke(index, std::move(st));
    };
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
        box->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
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
        return box;
    };
    const img::ShapeStroke st = l.stroke.value_or(img::ShapeStroke{});
    auto* dash = combo("shapeStrokeDash", {tr("Trait plein"), tr("Tirets"), tr("Points"), tr("Personnalisé…")}, strokeDashIndex(st), 0, 0,
                       tr("Définir le type de contour de la forme"), [](img::ShapeStroke& stroke, int i) {
                           if (i == 3) return;
                           stroke.dashes = img::strokeDashes(i);
                           stroke.dashOffset = 0;
                           if (i == 2) stroke.cap = img::LineCap::Round;
                       });
    connect(dash, &QComboBox::activated, this, [this, dash, current, set](int i) {
        if (i != 3) return;
        auto stroke = current();
        if (!stroke) return;
        if (editStrokeDashes(this, stroke->dashes, stroke->dashOffset, stroke->cap)) set(stroke);
        else {
            const QSignalBlocker block(dash);
            dash->setCurrentIndex(strokeDashIndex(*stroke));
        }
    });
    combo("shapeStrokeAlign", {tr("Intérieur"), tr("Centre"), tr("Extérieur")}, static_cast<int>(st.align), 0, 1, tr("Définir le type d'alignement du contour de la forme"),
          [](img::ShapeStroke& s2, int i) { s2.align = static_cast<img::StrokeAlign>(i); });
    combo("shapeStrokeCap", {tr("Plates"), tr("Arrondies"), tr("Carrées")}, static_cast<int>(st.cap), 1, 0, tr("Définir le type d'extrémités du contour de la forme"),
          [](img::ShapeStroke& s2, int i) { s2.cap = static_cast<img::LineCap>(i); });
    combo("shapeStrokeJoin", {tr("Onglet"), tr("Arrondis"), tr("Biseautés")}, static_cast<int>(st.join), 1, 1, tr("Définir le type d'angles du contour de la forme"),
          [](img::ShapeStroke& s2, int i) { s2.join = static_cast<img::LineJoin>(i); });
    sec->addLayout(grid);
}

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
        if (img::encodeFill(session_->layerFill(index, n)) == img::encodeFill(*cur)) return;
        const img::FillContent was = *cur;
        session_->setLayerFill(index, n);
        session_->commit(label);
        recorder::gradient(was, n, img::fillFrame(session_->doc().layer(index), session_->doc().bounds()));
        emit session_->layersChanged();
    };
    auto* bar = new GradientBar(img::fillGradientPreset(fill), Qt::black, Qt::white);
    bar->setObjectName(QStringLiteral("propertiesGradientBar"));
    bar->setMinimumWidth(140); // la même barre est plus large dans la boîte de dialogue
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
        const img::FillContent was = **before;
        before->reset();
        if (!changed) return;
        session_->commit(tr("Modifier le remplissage en dégradé"));
        recorder::gradient(was, *cur, img::fillFrame(*session_->doc().activeLayer(), session_->doc().bounds()));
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
            // Le début et la fin restent où ils sont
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
        img::FillContent was = cur ? *cur : img::FillContent{};
        was.angle = initialAngle->value_or(was.angle);
        initialAngle->reset();
        if (!changed) return;
        session_->commit(tr("Modifier l'angle du dégradé"));
        recorder::gradient(was, *cur, img::fillFrame(*session_->doc().activeLayer(), session_->doc().bounds()));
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

// Forme d'un calque de forme dynamique (section « Shape » de PhotoCraft) : L et H, puis pour un rectangle le rayon de
// tous les angles et celui de chaque angle (haut gauche, haut droit, bas gauche, bas droit). Un état par saisie
void PropertiesPanel::liveShapeSection(QVBoxLayout* v, int index)
{
    const img::LiveShape live = *img::liveShape(*session_->doc().layer(index).vmask);
    QVBoxLayout* sec = section(v, tr("Forme"));
    sec->parentWidget()->setEnabled(!session_->doc().layer(index).positionLocked() && !session_->isTransforming());
    const auto remember = [this](const img::LiveShape& n) {
        auto& defaults = tools_->shape;
        defaults.arrowStart = n.arrowStart;
        defaults.arrowEnd = n.arrowEnd;
        defaults.arrowWidth = n.arrowWidth;
        defaults.arrowLength = n.arrowLength;
        defaults.arrowConcavity = n.arrowConcavity;
    };
    const auto edit = [this, index, remember](const std::function<void(img::LiveShape&)>& change) {
        Session* ss = session_;
        if (!ss || index >= ss->doc().layerCount() || !ss->doc().layer(index).vmask) return;
        const img::LiveShape* cur = img::liveShape(*ss->doc().layer(index).vmask);
        if (!cur) return;
        img::LiveShape n = *cur;
        change(n);
        if (n.kind == img::LiveShape::Kind::Line && arrowDefaults_ == ss->doc().layer(index).uid) remember(n);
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
        b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        b->setMinimumWidth(82);
        return b;
    };
    if (live.kind == img::LiveShape::Kind::Line) {
        // Les pointes, leurs dimensions et la concavité appartiennent au trait sélectionné.
        auto* row = new QHBoxLayout;
        auto* weight = field("liveShapeWeight", live.weight, 0, 1000, 2, tr("Épaisseur"));
        connect(weight, &QDoubleSpinBox::valueChanged, this, [edit](double x) { edit([x](img::LiveShape& n) { n.weight = x; }); });
        row->addWidget(new QLabel(tr("Épaisseur")));
        row->addWidget(weight, 1);
        sec->addLayout(row);
        auto* flags = new QHBoxLayout;
        flags->addWidget(new QLabel(tr("Pointes")));
        const auto tip = [&](const char* name, const QString& label, bool img::LiveShape::*member) {
            auto* check = new QCheckBox(label);
            check->setObjectName(QLatin1String(name));
            check->setChecked(live.*member);
            connect(check, &QCheckBox::clicked, this, [edit, member](bool on) {
                edit([on, member](img::LiveShape& n) {
                    n.*member = on;
                    if (on && n.arrowWidth <= 0) n.arrowWidth = 5;
                    if (on && n.arrowLength <= 0) n.arrowLength = 10;
                });
            });
            flags->addWidget(check);
        };
        tip("liveShapeArrowStart", tr("Début"), &img::LiveShape::arrowStart);
        tip("liveShapeArrowEnd", tr("Fin"), &img::LiveShape::arrowEnd);
        sec->addLayout(flags);
        auto* grid = new QGridLayout;
        grid->setColumnStretch(1, 1);
        const auto measure = [&](int row, const char* name, const QString& label, double img::LiveShape::*member, double fallback) {
            const bool percent = member == &img::LiveShape::arrowConcavity;
            auto* spin = field(name, live.*member == 0 ? fallback : live.*member, percent ? -50 : 1, percent ? 50 : 5000, 2, label);
            if (percent) spin->setSuffix(QStringLiteral(" %"));
            grid->addWidget(new QLabel(label), row, 0);
            grid->addWidget(spin, row, 1);
            connect(spin, &QDoubleSpinBox::valueChanged, this, [edit, member](double x) {
                edit([x, member](img::LiveShape& n) { n.*member = x; });
            });
        };
        measure(0, "liveShapeArrowWidth", tr("Largeur"), &img::LiveShape::arrowWidth, 5);
        measure(1, "liveShapeArrowLength", tr("Longueur"), &img::LiveShape::arrowLength, 10);
        measure(2, "liveShapeArrowConcavity", tr("Concavité"), &img::LiveShape::arrowConcavity, 0);
        sec->addLayout(grid);
        auto* defaults = new QCheckBox(tr("Par défaut pour l’outil Trait"));
        defaults->setObjectName(QStringLiteral("liveShapeArrowDefault"));
        const uint64_t uid = session_->doc().layer(index).uid;
        defaults->setChecked(arrowDefaults_ == uid);
        connect(defaults, &QCheckBox::clicked, this, [this, uid, live, remember](bool on) {
            arrowDefaults_ = on ? std::optional(uid) : std::nullopt;
            if (on) remember(live);
        });
        sec->addWidget(defaults);
        return;
    }
    auto* size = new QHBoxLayout;
    auto* w = field("liveShapeWidth", live.rect[2], 1, 300000, 2, tr("Largeur"));
    auto* h = field("liveShapeHeight", live.rect[3], 1, 300000, 2, tr("Hauteur"));
    connect(w, &QDoubleSpinBox::valueChanged, this, [edit](double x) { edit([x](img::LiveShape& n) { n.rect[2] = x; }); });
    connect(h, &QDoubleSpinBox::valueChanged, this, [edit](double x) { edit([x](img::LiveShape& n) { n.rect[3] = x; }); });
    size->addWidget(new QLabel(tr("L :")));
    size->addWidget(w, 1);
    size->addWidget(new QLabel(tr("H :")));
    size->addWidget(h, 1);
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
    grid->addWidget(new QLabel(tr("Rayon des angles")), 0, 0, 1, 3);
    grid->addWidget(all, 0, 3);
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(3, 1);
    // Ordre de PhotoCraft ; les rayons sont rangés haut gauche, haut droit, bas droit, bas gauche
    const struct { const char* name; QString label; int corner; } corners[] = {
        {"liveShapeRadiusTopLeft", tr("Haut gauche"), 0},
        {"liveShapeRadiusTopRight", tr("Haut droit"), 1},
        {"liveShapeRadiusBottomLeft", tr("Bas gauche"), 3},
        {"liveShapeRadiusBottomRight", tr("Bas droit"), 2},
    };
    int cell = 0;
    const QString glyphs[] = {QStringLiteral("╭"), QStringLiteral("╮"), QStringLiteral("╰"), QStringLiteral("╯")};
    for (const auto& c : corners) {
        auto* b = field(c.name, live.radii[c.corner], 0, 150000, 2, c.label);
        const int corner = c.corner;
        connect(b, &QDoubleSpinBox::valueChanged, this, [edit, corner](double r) { edit([r, corner](img::LiveShape& n) { n.radii[corner] = r; }); });
        auto* mark = new QLabel(glyphs[cell]);
        mark->setToolTip(c.label);
        mark->setBuddy(b);
        grid->addWidget(mark, 1 + cell / 2, (cell % 2) * 2);
        grid->addWidget(b, 1 + cell / 2, (cell % 2) * 2 + 1);
        ++cell;
    }
    sec->addLayout(grid);
}

namespace {

// Une valeur tapée hors plage donne la borne la plus proche, un texte qui n'est pas un nombre rend l'ancienne ; une alerte le dit
// une fois (PhotoCraft #31690)
class MaskField : public QDoubleSpinBox {
public:
    using QDoubleSpinBox::QDoubleSpinBox;
    QValidator::State validate(QString& text, int& pos) const override
    {
        return !otherSign(text) && QDoubleSpinBox::validate(text, pos) == QValidator::Acceptable ? QValidator::Acceptable : QValidator::Intermediate; // fixup() la reprend
    }
    void fixup(QString& text) const override
    {
        QString typed = text;
        if (typed.endsWith(suffix())) typed.chop(suffix().size());
        bool number = false;
        const double v = otherSign(typed) ? 0 : locale().toDouble(typed.trimmed(), &number);
        number = number && std::isfinite(v);
        text = textFromValue(number ? std::clamp(v, minimum(), maximum()) : value()) + suffix();
        if (number && v >= minimum() && v <= maximum()) return;
        const char* why = number ? (decimals() ? "Une valeur comprise entre %1 et %2 est requise. La valeur la plus proche a été insérée."
                                               : "Un entier compris entre %1 et %2 est requis. La valeur la plus proche a été insérée.")
                                 : (decimals() ? "Saisie numérique incorrecte. Un nombre compris entre %1 et %2 est requis. La dernière valeur valide a été rétablie."
                                               : "Saisie numérique incorrecte. Un entier compris entre %1 et %2 est requis. La dernière valeur valide a été rétablie.");
        const QString message = QCoreApplication::translate("OptionsBar", why).arg(minimum()).arg(maximum());
        QWidget* top = window(); // le panneau se refait avec la valeur, son champ aussi
        QTimer::singleShot(0, top, [top, message] {
            if (!top->isVisible()) return;
            auto* box = new QMessageBox(QMessageBox::Warning, QStringLiteral("Imagine"), message, QMessageBox::Ok, top);
            box->setObjectName(QStringLiteral("maskEntryWarning"));
            box->setAttribute(Qt::WA_DeleteOnClose);
            box->open();
        });
    }

private:
    // Le séparateur décimal de l'autre usage annule la saisie : « 12.5 » en français (PhotoCraft #31690)
    bool otherSign(const QString& text) const { return text.contains(locale().decimalPoint() == QLatin1String(",") ? QLatin1Char('.') : QLatin1Char(',')); }
};

} // namespace

// Densité (%) et Contour progressif (px) d'un masque : curseur et champ, comme dans Photoshop ; le glisser change
// l'aspect, le lâcher fait un état d'historique. Noms : <prefix>Density, <prefix>Feather (+ « Field » pour les champs)
void PropertiesPanel::maskSliders(QObject* context, QVBoxLayout* sec, const QString& prefix, float density, float feather, bool enabled,
                                  const std::function<void(float, float, bool)>& set, const std::function<void()>& commit, bool tips)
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
        auto* slider = new ScaledSlider(k == 0 ? TrackScale::Linear : prefix == QLatin1String("vectorMask") ? TrackScale::VectorFeather : TrackScale::Cube);
        slider->setObjectName(r.name);
        const double scale = r.decimals ? 10.0 : 1.0; // contour progressif : dixièmes de pixel
        slider->setRange(0, static_cast<int>(r.max * scale));
        slider->setValue(static_cast<int>(std::lround(r.value * scale)));
        grid->addWidget(slider, k, 1);
        auto* spin = new MaskField;
        spin->setObjectName(r.name + QStringLiteral("Field"));
        spin->setRange(0, r.max);
        spin->setDecimals(r.decimals);
        spin->setSuffix(r.suffix);
        spin->setValue(r.value);
        setHomeValue(spin, k == 0 ? 100 : 0);
        slider->bringsHome(spin);
        spin->setKeyboardTracking(false);
        spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spin->setFixedWidth(72);
        grid->addWidget(spin, k, 2);
        slider->setEnabled(enabled);
        spin->setEnabled(enabled);
        if (tips) // PhotoCraft #31398
            for (QWidget* w : {grid->itemAtPosition(k, 0)->widget(), static_cast<QWidget*>(slider), static_cast<QWidget*>(spin)})
                w->setToolTip(k == 0 ? tr("Définir la densité du masque") : tr("Définir le contour progressif du masque"));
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
    const img::Layer* l = shownLayer();
    if (!l || !l->vmask) return;
    QVBoxLayout* sec = section(v, tr("Masque vectoriel"));
    maskSliders(this, sec, QStringLiteral("vectorMask"), l->vmask->density, l->vmask->feather, true, [this](float d, float f, bool validate) {
        onShownLayer([=, this] { session_->setVectorMaskProperties(d, f, validate); });
    }, [this] { onShownLayer([this] { session_->commitMaskEdit(); }); }, !l->shape); // pas de bulles pour le tracé d'une forme
    refineRow(sec, true);
}

void PropertiesPanel::refineRow(QVBoxLayout* sec, bool vector)
{
    // Les trois commandes Affiner agissent sur les pixels. PhotoCraft les montre grisées sur un masque vectoriel.
    auto* refine = new QWidget;
    refine->setObjectName(vector ? QStringLiteral("vectorMaskRefine") : QStringLiteral("maskRefine"));
    auto* fields = new QVBoxLayout(refine);
    fields->setContentsMargins(0, 0, 0, 0);
    fields->setSpacing(2);
    auto* first = new QHBoxLayout;
    first->addWidget(new QLabel(tr("Affiner :")));
    commandButton(first, "select.selectAndMask");
    fields->addLayout(first);
    auto* last = new QHBoxLayout;
    commandButton(last, "select.colorRange");
    commandButton(last, "image.adjustments.invert");
    fields->addLayout(last);
    refine->setEnabled(!vector);
    sec->addWidget(refine);
}

// Les masques composés du calque : leur liste, dès qu'il y en a deux, puis les commandes du masque choisi
void PropertiesPanel::maskList(QVBoxLayout* sec)
{
    const img::Layer* l = session_ ? session_->doc().activeLayer() : nullptr;
    if (!l || !l->mask) return;
    const img::LayerMask& first = *l->mask;
    const img::LayerMask& chosen = *session_->chosenMask();
    const int at = session_->doc().chosenMaskIndex();
    const bool several = first.count() > 1, locked = session_->maskLocked();
    // Une commande refait le panneau : elle attend que le geste soit fini
    const auto later = [this](std::function<void(Session*)> run) {
        QTimer::singleShot(0, this, [this, run = std::move(run)] {
            if (session_ && session_->hasMask()) run(session_);
        });
    };
    if (several) {
        auto* list = new QListWidget;
        list->setObjectName(QStringLiteral("maskList"));
        list->setAccessibleName(tr("Masques du calque"));
        list->setIconSize({14, 14});
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        for (int k = 0; k < first.count(); ++k) {
            const img::LayerMask& m = first.at(k);
            const QString op = m.inverted ? tr("%1, inversé").arg(Session::maskOpName(m.op)) : Session::maskOpName(m.op);
            auto* item = new QListWidgetItem(icons::get(QLatin1String(Session::maskOpIcon(m.op))), tr("%1 (%2)").arg(Session::maskName(m, k), op), list);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            item->setCheckState(m.enabled ? Qt::Checked : Qt::Unchecked);
            if (m.dynamic) item->setToolTip(tr("%1 : calculé d'après l'image").arg(item->text()));
            else item->setToolTip(item->text());
        }
        list->setCurrentRow(at);
        const int row = std::max(list->sizeHintForRow(0), 18);
        list->setFixedHeight(row * std::min(first.count(), 6) + 2 * list->frameWidth()); // au-delà de six, la liste défile
        list->scrollToItem(list->currentItem());
        connect(list, &QListWidget::currentRowChanged, this, [later](int k) { later([k](Session* s) {
            const bool other = k != s->doc().chosenMaskIndex() || !s->editingMask();
            s->chooseMask(k);
            if (other) recorder::maskEdit(recorder::Op::MaskChosen, 0, k);
        }); });
        connect(list, &QListWidget::itemChanged, this, [later, list](QListWidgetItem* item) {
            later([k = list->row(item), on = item->checkState() == Qt::Checked](Session* s) {
                s->setMaskEnabled(on, -1, k);
                recorder::maskEdit(recorder::Op::MaskEnabled, on, k);
            });
        });
        sec->addWidget(list);
        auto* line = new QHBoxLayout;
        line->addWidget(new QLabel(tr("Opération :")));
        auto* ops = new QComboBox;
        ops->setObjectName(QStringLiteral("maskOp"));
        ops->setAccessibleName(tr("Opération du masque"));
        for (const img::MaskOp op : {img::MaskOp::Add, img::MaskOp::Subtract, img::MaskOp::Intersect, img::MaskOp::Exclude})
            ops->addItem(icons::get(QLatin1String(Session::maskOpIcon(op))), Session::maskOpName(op), int(op));
        ops->setCurrentIndex(ops->findData(int(chosen.op)));
        ops->setEnabled(!locked);
        connect(ops, &QComboBox::activated, this, [later, ops](int i) { later([op = img::MaskOp(ops->itemData(i).toInt())](Session* s) {
                if (s->setMaskOp(op)) recorder::maskEdit(recorder::Op::MaskOperation, int(op));
            }); });
        line->addWidget(ops, 1);
        sec->addLayout(line);
    }
    auto* row = new QHBoxLayout;
    const auto button = [&](const char* name, const char* icon, const QString& tip, bool enabled, std::function<void(Session*)> run) {
        auto* b = new QToolButton;
        b->setObjectName(QLatin1String(name));
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setToolTip(tip);
        b->setAccessibleName(tip);
        b->setAutoRaise(true);
        b->setEnabled(enabled);
        connect(b, &QToolButton::clicked, this, [later, run = std::move(run)] { later(run); });
        row->addWidget(b);
        return b;
    };
    commandButton(row, "layer.layerMask.addAnother", "square-plus");
    QToolButton* invert = button("maskInverted", "contrast", tr("Inverser le masque de fusion"), !locked, [on = !chosen.inverted](Session* s) {
        if (s->setMaskInverted(on)) recorder::maskEdit(recorder::Op::MaskInverted, on);
    });
    invert->setCheckable(true);
    invert->setChecked(chosen.inverted);
    if (several) {
        button("maskUp", "chevron-up", tr("Monter le masque"), session_->canMoveMask(-1), [](Session* s) {
            if (s->moveMask(-1)) recorder::maskEdit(recorder::Op::MaskMoved, -1);
        });
        button("maskDown", "chevron-down", tr("Descendre le masque"), session_->canMoveMask(1), [](Session* s) {
            if (s->moveMask(1)) recorder::maskEdit(recorder::Op::MaskMoved, 1);
        });
    }
    row->addStretch(1);
    sec->addLayout(row);
}

// Tout ce que montre la page du masque, sauf les réglages du masque dynamique : tant que cela ne change pas, ses curseurs et
// sa courbe restent en place, avec le point choisi
static QString maskPageState(const Session& s)
{
    const img::Layer* l = s.doc().activeLayer();
    if (!l || !l->mask) return {};
    QStringList out{QString::number(s.doc().chosenMaskIndex()), QString::number(s.maskLocked()), QString::number(img::showsOwnImage(*l)), QString::number(l->pixelsLocked())};
    l->mask->each([&](const img::LayerMask& m) {
        out << QStringLiteral("%1 %2 %3 %4 %5 %6 %7").arg(m.id).arg(m.enabled).arg(m.inverted).arg(int(m.op)).arg(m.density).arg(m.feather).arg(m.dynamic ? int(m.dynamic->kind) : -1) << QString::fromStdString(m.name);
    });
    if (l->vmask) out << QStringLiteral("v %1 %2").arg(l->vmask->density).arg(l->vmask->feather);
    return out.join(QLatin1Char('\n'));
}

// La courbe du masque dynamique : le geste fini fait un état d'historique
bool PropertiesPanel::eventFilter(QObject* watched, QEvent* event)
{
    if ((event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::KeyRelease) && watched->objectName() == QLatin1String("dynamicMaskCurve"))
        QTimer::singleShot(0, this, [this] {
            if (session_ && session_->commitMaskEdit()) recorder::dynamicMask(*session_);
        });
    return QWidget::eventFilter(watched, event);
}

void PropertiesPanel::dynamicMaskFields(QVBoxLayout* sec)
{
    if (!session_ || !session_->hasMask() || !session_->chosenMask()->dynamic) return;
    const img::DynamicMask now = *session_->chosenMask()->dynamic;
    const img::Layer& layer = *session_->doc().activeLayer();
    const bool enabled = !session_->maskLocked(), own = img::showsOwnImage(layer);
    // Le geste règle le masque en direct ; validé, il fait un état d'historique
    const auto edit = [this](const std::function<void(img::DynamicMask&)>& change, bool validate) {
        if (!session_ || !session_->hasMask() || !session_->chosenMask()->dynamic) return;
        img::DynamicMask d = *session_->chosenMask()->dynamic;
        change(d);
        session_->setDynamicMask(d, false);
        if (validate && session_->commitMaskEdit()) recorder::dynamicMask(*session_);
    };
    const auto commit = [this] {
        if (session_ && session_->commitMaskEdit()) recorder::dynamicMask(*session_);
    };
    std::vector<std::function<void(const img::DynamicMask&)>> show; // les champs suivent Annuler et les autres commandes

    auto* line = new QHBoxLayout;
    line->addWidget(new QLabel(tr("D'après :")));
    auto* source = new QComboBox;
    source->setObjectName(QStringLiteral("dynamicMaskSource"));
    source->setAccessibleName(tr("Ce que lit le masque dynamique"));
    source->addItem(layer.group ? tr("Ce groupe") : tr("Ce calque"), int(img::DynamicMask::Source::Own));
    source->addItem(tr("Les calques en dessous"), int(img::DynamicMask::Source::Below));
    {
        // Le choix impossible reste montré, grisé, et dit pourquoi
        auto* items = qobject_cast<QStandardItemModel*>(source->model());
        if (!own) {
            items->item(0)->setEnabled(false);
            items->item(0)->setToolTip(tr("Ce calque ne montre rien seul."));
        }
        img::DynamicMask below = now;
        below.source = img::DynamicMask::Source::Below;
        if (const std::string why = img::dynamicMaskRefusal(session_->doc(), session_->doc().active(), below); !why.empty()) {
            items->item(1)->setEnabled(false);
            items->item(1)->setToolTip(QString::fromStdString(why));
        }
    }
    show.push_back([source, own](const img::DynamicMask& d) { source->setCurrentIndex(own && d.source == img::DynamicMask::Source::Own ? 0 : 1); });
    source->setEnabled(enabled);
    connect(source, &QComboBox::activated, this, [edit, source](int i) {
        edit([v = img::DynamicMask::Source(source->itemData(i).toInt())](img::DynamicMask& d) { d.source = v; }, true);
    });
    line->addWidget(source, 1);
    sec->addLayout(line);

    if (now.kind == img::DynamicMask::Kind::Luminosity) {
        auto** place = new CurveEditor*(nullptr);
        auto* curve = *place = new CurveEditor([edit, place] {
            const img::CurvePoints points = (*place)->points();
            edit([&](img::DynamicMask& d) { d.curve = points; }, false);
        });
        connect(curve, &QObject::destroyed, [place] { delete place; });
        curve->setObjectName(QStringLiteral("dynamicMaskCurve"));
        curve->setAccessibleName(tr("Valeur du masque selon la luminosité"));
        curve->setToolTip(tr("De gauche à droite, du noir au blanc de l'image ; de bas en haut, du noir au blanc du masque"));
        curve->setEnabled(enabled);
        curve->installEventFilter(this); // le bouton relâché, ou la touche Suppr, fait l'état d'historique
        show.push_back([curve](const img::DynamicMask& d) {
            if (curve->points() != d.curve && !(d.curve.empty() && curve->points() == img::CurvePoints{{0, 0}, {1, 1}})) curve->setPoints(d.curve);
        });
        // L'histogramme de ce que lit le masque, refait un peu après un changement de l'image
        auto* later = new QTimer(curve);
        later->setSingleShot(true);
        connect(later, &QTimer::timeout, curve, [this, curve, read = std::weak_ptr<const img::Document>()]() mutable {
            if (!session_ || !session_->hasMask() || !session_->chosenMask()->dynamic) return;
            const img::DynamicMask& d = *session_->chosenMask()->dynamic;
            if (d.seen && read.lock() == d.seen) return;
            read = d.seen;
            curve->setHistogram(img::dynamicMaskHistogram(session_->doc(), session_->doc().active(), d), QColor(150, 150, 150));
        });
        show.push_back([later](const img::DynamicMask&) { later->start(150); });
        sec->addWidget(curve, 0, Qt::AlignHCenter);
    }

    auto* grid = new QGridLayout;
    grid->setColumnStretch(1, 1);
    const auto row = [&](const char* name, const QString& label, const QString& suffix, double max, int decimals, TrackScale scale, double factor, float img::DynamicMask::*value) {
        const int k = grid->rowCount();
        grid->addWidget(new QLabel(label), k, 0);
        auto* slider = new ScaledSlider(scale);
        slider->setObjectName(QLatin1String(name));
        slider->setAccessibleName(label);
        const double steps = decimals ? 10.0 : 1.0;
        slider->setRange(0, static_cast<int>(max * steps));
        grid->addWidget(slider, k, 1);
        auto* spin = new QDoubleSpinBox;
        spin->setObjectName(QLatin1String(name) + QStringLiteral("Field"));
        spin->setRange(0, max);
        spin->setDecimals(decimals);
        spin->setSuffix(suffix);
        spin->setKeyboardTracking(false);
        spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spin->setFixedWidth(72);
        grid->addWidget(spin, k, 2);
        slider->setEnabled(enabled);
        spin->setEnabled(enabled);
        const auto shown = [value, factor](const img::DynamicMask& d) { return static_cast<double>(d.*value) * factor; };
        show.push_back([=](const img::DynamicMask& d) {
            const QSignalBlocker a(slider), b(spin);
            if (std::lround(shown(d) * steps) != slider->value()) slider->setValue(static_cast<int>(std::lround(shown(d) * steps)));
            spin->setValue(shown(d));
        });
        const auto set = [edit, value, factor](double v, bool validate) {
            edit([&](img::DynamicMask& d) {
                d.*value = static_cast<float>(v / factor);
                // Le rayon fin ne dépasse pas le rayon large : l'autre le suit
                if (value == &img::DynamicMask::fine) d.coarse = std::max(d.coarse, d.fine);
                if (value == &img::DynamicMask::coarse) d.fine = std::min(d.fine, d.coarse);
            }, validate);
        };
        connect(slider, &QSlider::valueChanged, this, [=] {
            {
                const QSignalBlocker b(spin);
                spin->setValue(slider->value() / steps);
            }
            set(slider->value() / steps, !slider->isSliderDown());
        });
        connect(slider, &QSlider::sliderReleased, this, commit);
        connect(spin, &QDoubleSpinBox::valueChanged, this, [=](double v) { set(v, true); });
    };
    using D = img::DynamicMask;
    const QString degrees = QStringLiteral("°"), px = QStringLiteral(" px");
    if (now.kind == D::Kind::Hue) {
        row("dynamicMaskHue", tr("Teinte :"), degrees, 360, 0, TrackScale::Linear, 1, &D::hue);
        row("dynamicMaskWidth", tr("Largeur :"), degrees, 360, 0, TrackScale::Linear, 1, &D::width);
        row("dynamicMaskSoftness", tr("Adoucissement :"), degrees, 180, 0, TrackScale::Linear, 1, &D::softness);
        row("dynamicMaskSaturation", tr("Saturation minimale :"), QStringLiteral(" %"), 100, 0, TrackScale::Linear, 100, &D::saturation);
    } else if (now.kind == D::Kind::Band) {
        row("dynamicMaskFine", tr("Rayon fin :"), px, D::kMaxRadius, 1, TrackScale::Cube, 1, &D::fine);
        row("dynamicMaskCoarse", tr("Rayon large :"), px, D::kMaxRadius, 1, TrackScale::Cube, 1, &D::coarse);
        row("dynamicMaskGain", tr("Intensité :"), QStringLiteral(" ×"), D::kMaxGain, 1, TrackScale::Cube, 1, &D::gain);
    }
    sec->addLayout(grid);
    if (now.kind == D::Kind::Hue) {
        // Pipette : la teinte cliquée devient le centre de la plage ; une couleur terne abaisse la saturation minimale pour être choisie
        auto* pick = new QToolButton;
        pick->setObjectName(QStringLiteral("dynamicMaskPick"));
        pick->setIcon(icons::get(QStringLiteral("pipette")));
        pick->setText(tr("Prélever la teinte"));
        pick->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        pick->setCheckable(true);
        pick->setEnabled(enabled);
        pick->setToolTip(tr("Cliquer dans l'image sur la couleur à choisir"));
        const auto armed = std::make_shared<bool>(false);
        connect(pick, &QToolButton::toggled, this, [this, armed, edit, self = QPointer<QToolButton>(pick)](bool on) {
            if (!on) {
                if (*armed) imagepick::stop();
                return;
            }
            // start() peut finir aussitôt, sans image à montrer
            *armed = true;
            imagepick::start(
                this,
                [this, edit](QPoint p, Qt::KeyboardModifiers) {
                    if (!session_ || !session_->hasMask() || !session_->chosenMask()->dynamic) return;
                    const auto found = img::dynamicMaskHueAt(session_->doc(), session_->doc().active(), *session_->chosenMask()->dynamic, p.x(), p.y(), imagepick::sampleSize());
                    if (!found) {
                        emit session_->refused(tr("Pas de teinte à cet endroit : l'image y est grise ou transparente."));
                        return;
                    }
                    edit([&](img::DynamicMask& d) {
                        d.hue = std::round(found->first);
                        d.saturation = std::min(d.saturation, std::floor(found->second * 100) / 100);
                    }, true);
                },
                [armed, self] {
                    if (!std::exchange(*armed, false) || !self) return;
                    const QSignalBlocker block(self.data());
                    self->setChecked(false);
                });
        });
        // Le panneau refait pour un autre masque ou un autre calque : le clic ne le concernerait plus
        connect(pick, &QObject::destroyed, this, [armed] {
            // Le bouton est à moitié détruit : la fin de la prise ne doit plus y toucher
            if (std::exchange(*armed, false)) imagepick::stop();
        });
        sec->addWidget(pick, 0, Qt::AlignLeft);
    }
    auto* convert = new QHBoxLayout;
    commandButton(convert, "layer.layerMask.paintDynamic", nullptr);
    sec->addLayout(convert);

    const auto fill = [show = std::move(show)](const img::DynamicMask& d) {
        for (const auto& f : show) f(d);
    };
    fill(now);
    // Annuler, une autre commande : les mêmes champs prennent les nouvelles valeurs
    refreshLayer_ = [this, fill, state = maskPageState(*session_), below = img::dynamicMaskRefusal(session_->doc(), session_->doc().active(), [&] { D d = now; d.source = D::Source::Below; return d; }())] {
        if (!session_->hasMask() || !session_->chosenMask()->dynamic || maskPageState(*session_) != state) return false;
        D d = *session_->chosenMask()->dynamic;
        fill(d);
        d.source = D::Source::Below;
        return img::dynamicMaskRefusal(session_->doc(), session_->doc().active(), d) == below;
    };
}

void PropertiesPanel::maskBody(QVBoxLayout* v)
{
    QVBoxLayout* sec = section(v, tr("Masque de fusion"));
    const img::LayerMask* chosen = session_ ? session_->chosenMask() : nullptr;
    maskList(sec);
    dynamicMaskFields(sec);
    maskSliders(this, sec, QStringLiteral("mask"), chosen ? chosen->density : 1.f, chosen ? chosen->feather : 0.f, chosen,
                [this](float d, float f, bool validate) {
                    if (session_) session_->setMaskProperties(d, f, validate);
                }, [this] {
                    if (session_) session_->commitMaskEdit();
                });
    refineRow(sec, false);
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
