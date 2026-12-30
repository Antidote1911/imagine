#include "layerstyledialog.h"
#include "adjustdialogs.h"
#include "angledial.h"
#include "channeldialogs.h"
#include "colorpicker.h"
#include "curveeditor.h"

#include "scaledslider.h"
#include "blendcombo.h"
#include "gradienteditor.h"
#include "gradientpicker.h"
#include "presetpanel.h"
#include "imagepick.h"
#include "icons.h"
#include "patternpicker.h"
#include "stylepicker.h"

#include "contourlibrary.h"
#include "core/gradientpresets.h"

#include <QActionGroup>
#include <QButtonGroup>
#include <QCheckBox>
#include <QLinearGradient>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QSignalBlocker>
#include <QWheelEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSlider>
#include <QStackedWidget>
#include <QToolButton>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWidgetAction>

#include <algorithm>
#include <numbers>
#include <cmath>
#include <tuple>

using img::Effect;
using img::FxKind;

namespace {

constexpr int kBlending = static_cast<int>(FxKind::Count); // page des Options de fusion
constexpr int kBevelContour = kBlending + 1;
constexpr int kBevelTexture = kBlending + 2;
constexpr int kStyles = kBlending + 3; // liste des styles prédéfinis

constexpr const auto& kOrder = img::kEffectOrder;
bool multiple(FxKind k) { return img::severalEffects(k); } // bouton « + »
bool full(FxKind k, const img::LayerStyle& style) { return img::fullOfEffects(style, k); }

QString kindName(FxKind k) { return QString::fromStdString(img::effectName(k)); }

QColor toQColor(const std::array<float, 3>& c) { return QColor::fromRgbF(c[0], c[1], c[2]); }
std::array<float, 3> fromQColor(const QColor& q) { return {static_cast<float>(q.redF()), static_cast<float>(q.greenF()), static_cast<float>(q.blueF())}; }

QIcon swatchIcon(const QColor& c)
{
    QPixmap pm(36, 18);
    pm.fill(c);
    QPainter p(&pm);
    p.setPen(QColor(120, 120, 120));
    p.drawRect(pm.rect().adjusted(0, 0, -1, -1));
    return QIcon(pm);
}

// Même ordre que dans la bibliothèque de motifs.
// La vue de la liste des motifs, gardée tant qu'Imagine est ouvert : texte seul, vignettes petites ou grandes, listes
int patternView = 1;

class PatternRows : public QStyledItemDelegate {
public:
    explicit PatternRows(QListView* view) : QStyledItemDelegate(view), view_(view) {}
    void show(int look)
    {
        look_ = look;
        const bool grid = look == 1 || look == 2;
        const int side = look == 2 || look == 4 ? 64 : 32;
        view_->setViewMode(grid ? QListView::IconMode : QListView::ListMode);
        view_->setMovement(QListView::Static);
        view_->setResizeMode(QListView::Adjust);
        view_->setIconSize({side, side});
        view_->setGridSize(grid ? QSize(side + 8, side + 8) : QSize());
        view_->setMinimumWidth(320);
    }

protected:
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        if (look_ == 0) option->features &= ~QStyleOptionViewItem::HasDecoration, option->icon = {}, option->decorationSize = {};
        if (look_ == 1 || look_ == 2) option->text.clear(), option->features &= ~QStyleOptionViewItem::HasDisplay;
    }

private:
    QListView* view_;
    int look_ = 1;
};

std::vector<const img::Pattern*> flatPatterns()
{
    std::vector<const img::Pattern*> v;
    for (const img::PatternGroup& g : PatternLibrary::instance().groups())
        for (const img::Pattern& p : g.items) v.push_back(&p);
    return v;
}


// Les identifiants sont ceux du format de style enregistré par Imagine.
QString defaultEffectKey(FxKind kind)
{
    return QStringLiteral("styles/defaults/%1").arg(int(kind));
}

// Réglages du dernier OK gardés d'un lancement à l'autre (PhotoCraft, STARTS_FROM_LAST) ; ceux de la lueur externe, du
// contour, du satin et du biseau ne valent que pour la session.
bool savedBetweenRuns(FxKind kind)
{
    return kind == FxKind::DropShadow || kind == FxKind::InnerShadow || kind == FxKind::InnerGlow || kind == FxKind::ColorOverlay || kind == FxKind::GradientOverlay;
}

QString lastEffectKey(FxKind kind)
{
    return QStringLiteral("styles/last/%1").arg(int(kind));
}

QByteArray effectBytes(const Effect& effect)
{
    const auto bytes = img::encodeStyle({true, {effect}});
    return QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
}

std::optional<Effect> readEffect(const QSettings& settings, const QString& key, FxKind kind)
{
    const auto bytes = settings.value(key).toByteArray();
    if (bytes.isEmpty()) return {};
    auto style = img::decodeStyle(reinterpret_cast<const uint8_t*>(bytes.constData()), size_t(bytes.size()));
    if (!style || style->items.size() != 1 || style->items.front().kind != kind) return {};
    return std::move(style->items.front());
}

std::optional<Effect> readEffectDefault(const QSettings& settings, FxKind kind) { return readEffect(settings, defaultEffectKey(kind), kind); }

} // namespace

// Réglages du dernier OK : un nouvel effet de ces genres part d'eux, comme dans Photoshop (PhotoCraft)
static std::array<std::optional<Effect>, static_cast<size_t>(FxKind::Count)> lastEffects;

static void setLastEffect(FxKind kind, std::optional<Effect> effect)
{
    if (savedBetweenRuns(kind)) {
        if (effect) QSettings().setValue(lastEffectKey(kind), effectBytes(*effect));
        else QSettings().remove(lastEffectKey(kind));
    }
    lastEffects[static_cast<size_t>(kind)] = std::move(effect);
}

void LayerStyleDialog::forgetLastEffects() { lastEffects = {}; }

void LayerStyleDialog::keepLastEffects()
{
    // Le dernier effet actif ajouté ou changé dans la boîte ; un effet laissé tel quel ne compte pas
    for (const FxKind k : {FxKind::DropShadow, FxKind::InnerShadow, FxKind::OuterGlow, FxKind::InnerGlow, FxKind::Stroke, FxKind::ColorOverlay,
                           FxKind::GradientOverlay, FxKind::Satin, FxKind::BevelEmboss}) {
        const Effect* last = nullptr;
        for (const Effect& e : state_.style.items) {
            if (e.kind != k || !e.enabled) continue;
            const auto& was = start_.style.items;
            if (std::none_of(was.begin(), was.end(), [&](const Effect& o) { return effectBytes(o) == effectBytes(e); })) last = &e;
        }
        if (!last) continue;
        Effect kept = *last;
        // Un dégradé d'une seule couleur, venu d'un fichier, n'est pas repris : le reste des réglages, si
        if (k == FxKind::GradientOverlay && kept.gradient.stops.size() < 2) kept.gradient = img::defaultEffect(k).gradient;
        setLastEffect(k, std::move(kept));
    }
}

void LayerStyleDialog::markLoaded()
{
    for (Effect& e : state_.style.items) e.loaded = e.kind == FxKind::PatternOverlay;
}

void LayerStyleDialog::setLink(Effect& e, bool on)
{
    // Le décalage passe d'un repère à l'autre (calque, document) : le motif reste en place (PhotoCraft, relinked)
    if (e.loaded && e.link != on) {
        e.phaseX += on ? -state_.frameX : state_.frameX;
        e.phaseY += on ? -state_.frameY : state_.frameY;
    }
    e.link = on;
}

namespace {
// Chaque moitié garde son propre arrêt de tabulation et sa valeur accessible. La barre
// commune dessine les triangles pour pouvoir réunir deux moitiés qui se superposent.
class BlendHandle final : public QSlider {
public:
    explicit BlendHandle(QWidget* parent) : QSlider(Qt::Horizontal, parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setRange(0, 255);
        setFocusPolicy(Qt::StrongFocus);
    }

protected:
    void paintEvent(QPaintEvent*) override {}
};
} // namespace

BlendIfSlider::BlendIfSlider(const QString& label, std::function<void(const img::BlendRange&)> changed) : changed_(std::move(changed))
{
    setMinimumSize(220, 40);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    const QString names[] = {tr("Noir bas, %1"), tr("Noir haut, %1"), tr("Blanc bas, %1"), tr("Blanc haut, %1")};
    for (int k = 0; k < 4; ++k) {
        auto* handle = new BlendHandle(this);
        handles_[k] = handle;
        handle->setAccessibleName(names[k].arg(label));
        handle->installEventFilter(this);
        connect(handle, &QSlider::valueChanged, this, [this, k](int v) { dragHalf(k, v, false); });
    }
    syncHandles();
}

void BlendIfSlider::setRange(const img::BlendRange& range)
{
    range_ = range;
    syncHandles();
    update();
}

void BlendIfSlider::syncHandles()
{
    for (int k = 0; k < 4; ++k) {
        const QSignalBlocker block(handles_[k]);
        handles_[k]->setValue(value(k));
        handles_[k]->setGeometry(xOf(value(k)) - 5, bar().bottom() + 1, 11, 11);
    }
}

void BlendIfSlider::dragHalf(int half, int v, bool split)
{
    if (half < 0 || half >= 4) return;
    img::BlendRange next = range_;
    auto* pair = half < 2 ? next.black : next.white;
    const int side = half % 2;
    // Les points noir et blanc se croisent. Seules les deux moitiés d'un même point restent ordonnées.
    if (split) {
        pair[side] = static_cast<uint8_t>(std::clamp(v, 0, 255));
        if (pair[0] > pair[1]) pair[side ^ 1] = pair[side];
    } else {
        const int delta = std::clamp(v - pair[side], -pair[0], 255 - pair[1]);
        for (int i = 0; i < 2; ++i) pair[i] = static_cast<uint8_t>(pair[i] + delta);
    }
    if (next == range_) {
        syncHandles();
        return;
    }
    setRange(next);
    if (changed_) changed_(range_);
}

int BlendIfSlider::nearest(int x) const
{
    // À distance égale, viser le côté du triangle sous la souris. Si les deux triangles
    // entiers coïncident, la moitié gauche donne le noir et la moitié droite le blanc.
    int best = 0;
    const auto rank = [&](int k) {
        const int dx = x - xOf(value(k));
        return std::tuple{std::abs(dx), (k % 2 == 1) != (dx > 0), (k >= 2) != (dx > 0)};
    };
    for (int k = 1; k < 4; ++k)
        if (rank(k) < rank(best)) best = k;
    return best;
}

void BlendIfSlider::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton) return;
    grab_ = nearest(qRound(e->position().x()));
    before_ = range_;
    handles_[grab_]->setFocus(Qt::MouseFocusReason);
}

void BlendIfSlider::mouseMoveEvent(QMouseEvent* e)
{
    if (grab_ < 0) return;
    const double t = (e->position().x() - bar().left()) / std::max(1, bar().width() - 1);
    dragHalf(grab_, qRound(255 * t), e->modifiers().testFlag(Qt::AltModifier));
}

void BlendIfSlider::mouseReleaseEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton) grab_ = -1;
}

void BlendIfSlider::wheelEvent(QWheelEvent* e)
{
    const int delta = e->angleDelta().y();
    for (int k = 0; k < 4; ++k)
        if (delta && handles_[k]->hasFocus()) {
            if (k != turning_ || (delta > 0) != (turned_ > 0)) turned_ = 0;
            turning_ = k;
            turned_ += delta;
            const int notches = turned_ / 120; // les morceaux de cran s'additionnent
            turned_ -= notches * 120;
            if (notches) dragHalf(k, value(k) + notches * (e->modifiers().testFlag(Qt::ShiftModifier) ? 10 : 1), e->modifiers().testFlag(Qt::AltModifier));
            e->accept();
            return;
        }
    e->ignore();
}

bool BlendIfSlider::eventFilter(QObject* object, QEvent* e)
{
    if (e->type() == QEvent::FocusIn || e->type() == QEvent::FocusOut) update();
    if (e->type() != QEvent::KeyPress) return false;
    const auto* key = static_cast<QKeyEvent*>(e);
    if (key->key() == Qt::Key_Escape && grab_ >= 0) {
        grab_ = -1;
        if (range_ != before_) {
            setRange(before_);
            if (changed_) changed_(range_);
        }
        return true;
    }
    const int k = static_cast<int>(std::find(handles_.begin(), handles_.end(), object) - handles_.begin());
    if (k >= 4) return false;
    const int step = key->modifiers().testFlag(Qt::ShiftModifier) ? 10 : 1;
    int v = value(k);
    switch (key->key()) {
    case Qt::Key_Left:
    case Qt::Key_Down: v -= step; break;
    case Qt::Key_Right:
    case Qt::Key_Up: v += step; break;
    case Qt::Key_PageDown: v -= 10; break;
    case Qt::Key_PageUp: v += 10; break;
    case Qt::Key_Home: v = 0; break;
    case Qt::Key_End: v = 255; break;
    default: return false;
    }
    dragHalf(k, v, key->modifiers().testFlag(Qt::AltModifier));
    return true;
}

void BlendIfSlider::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRect b = bar();
    QLinearGradient g(b.topLeft(), b.topRight());
    g.setColorAt(0, Qt::black);
    g.setColorAt(1, color_);
    p.fillRect(b, g);
    p.setPen(palette().color(QPalette::Mid));
    p.drawRect(b.adjusted(0, 0, -1, -1));
    const auto text = [](uint8_t a, uint8_t c) { return a == c ? QString::number(a) : QStringLiteral("%1/%2").arg(a).arg(c); };
    p.setPen(palette().color(isEnabled() ? QPalette::WindowText : QPalette::PlaceholderText));
    p.drawText(QRect(0, 0, width() / 2, 14), Qt::AlignLeft | Qt::AlignVCenter, text(range_.black[0], range_.black[1]));
    p.drawText(QRect(width() / 2, 0, width() / 2, 14), Qt::AlignRight | Qt::AlignVCenter, text(range_.white[0], range_.white[1]));
    const auto tri = [&](int v, bool dark, int half) {
        const int x = xOf(v), y = b.bottom() + 2;
        QPolygon t;
        if (half < 0) t << QPoint(x, y) << QPoint(x - 5, y + 8) << QPoint(x + 5, y + 8);
        else if (half == 0) t << QPoint(x, y) << QPoint(x - 5, y + 8) << QPoint(x, y + 8);
        else t << QPoint(x, y) << QPoint(x, y + 8) << QPoint(x + 5, y + 8);
        p.setPen(QColor(150, 150, 150));
        p.setBrush(dark ? Qt::black : Qt::white);
        p.drawPolygon(t);
    };
    for (int k : {0, 2}) {
        if (value(k) == value(k + 1)) {
            const bool shared = value(k) == value(2 - k) && value(2 - k) == value(3 - k);
            tri(value(k), k == 0, shared ? k / 2 : -1);
        } else {
            tri(value(k), k == 0, 0);
            tri(value(k + 1), k == 0, 1);
        }
    }
    for (int k = 0; k < 4; ++k)
        if (handles_[k]->hasFocus()) {
            p.setPen(QPen(palette().color(QPalette::Highlight), 2));
            const int x = xOf(value(k));
            p.drawLine(x - (k % 2 ? 0 : 5), b.bottom() + 12, x + (k % 2 ? 5 : 0), b.bottom() + 12);
        }
}

LayerStyleDialog::LayerStyleDialog(QWidget* parent, State start, std::optional<FxKind> page, std::function<void(const State&)> preview, bool group)
    : QDialog(parent), state_(std::move(start)), start_(state_), preview_(std::move(preview)), group_(group)
{
    setWindowTitle(tr("Style de calque"));
    markLoaded();
    for (int k = 0; k < static_cast<int>(FxKind::Count); ++k) stash_[static_cast<size_t>(k)] = img::defaultEffect(static_cast<FxKind>(k));
    connect(this, &QDialog::accepted, this, &LayerStyleDialog::keepLastEffects);

    auto* root = new QHBoxLayout(this);
    // Colonne de gauche : la liste et ses boutons (fx, monter, descendre, supprimer). « Styles » ouvre la liste
    // des styles prédéfinis à droite, comme dans Photoshop
    auto* left = left_ = new QVBoxLayout;
    list_ = new QTreeWidget;
    list_->setObjectName(QStringLiteral("styleList"));
    list_->setHeaderHidden(true);
    list_->setColumnCount(2);
    list_->setRootIsDecorated(false);
    list_->setIndentation(14);
    list_->header()->setStretchLastSection(false);
    list_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    list_->header()->resizeSection(1, 24);
    list_->setFixedWidth(220);
    left->addWidget(list_, 1);
    auto* tools = new QHBoxLayout;
    auto* fx = new QToolButton;
    fx->setText(QStringLiteral("fx"));
    fx->setToolTip(tr("Ajouter un effet"));
    fx->setPopupMode(QToolButton::InstantPopup);
    auto* fxMenu = new QMenu(fx);
    for (FxKind k : kOrder) fxMenu->addAction(kindName(k), this, [this, k] { showEffect(k, true); });
    fx->setMenu(fxMenu);
    auto* up = new QToolButton;
    up->setText(QStringLiteral("▲"));
    up->setToolTip(tr("Monter l'effet"));
    auto* down = new QToolButton;
    down->setText(QStringLiteral("▼"));
    down->setToolTip(tr("Descendre l'effet"));
    auto* trash = new QToolButton;
    trash->setText(QStringLiteral("🗑"));
    trash->setToolTip(tr("Supprimer l'effet"));
    trash->setObjectName(QStringLiteral("deleteEffect"));
    tools->addWidget(fx);
    tools->addStretch();
    tools->addWidget(up);
    tools->addWidget(down);
    tools->addWidget(trash);
    left->addLayout(tools);
    root->addLayout(left);

    pages_ = new QStackedWidget;
    pages_->setMinimumWidth(430);
    root->addWidget(pages_, 1);

    // Colonne de droite
    auto* right = new QVBoxLayout;
    auto* ok = new QPushButton(tr("OK"));
    ok->setDefault(true);
    auto* cancel = new QPushButton(tr("Annuler"));
    auto* newStyle = new QPushButton(tr("Nouveau style…"));
    newStyle->setObjectName(QStringLiteral("newStyle"));
    connect(newStyle, &QPushButton::clicked, this, [this] {
        // Le style en cours dans la boîte, avec ses options de fusion au choix (panneau Styles, après les groupes)
        img::StylePreset p;
        p.style = state_.style;
        p.blend = state_.blend;
        p.fill = static_cast<uint8_t>(state_.fill * 255 / 100);
        p.opacity = static_cast<uint8_t>(state_.opacity * 255 / 100);
        const auto answer = askNewStyle(this, StyleLibrary::instance().nextName(), p);
        if (!answer) return;
        p.name = answer->name.toStdString();
        if (!answer->effects) p.style.items.clear();
        if (!answer->blending) p.blend.reset(), p.fill.reset(), p.opacity.reset();
        StyleLibrary::instance().add(std::move(p));
    });
    previewBox_ = new QCheckBox(tr("Aperçu"));
    previewBox_->setChecked(true);
    swatch_ = new QLabel;
    swatch_->setObjectName(QStringLiteral("layerStyleSwatch"));
    swatch_->setFixedSize(64, 64);
    swatch_->setFrameShape(QFrame::Box);
    right->addWidget(ok);
    right->addWidget(cancel);
    right->addWidget(newStyle);
    right->addWidget(previewBox_);
    right->addWidget(swatch_, 0, Qt::AlignHCenter);
    right->addStretch();
    root->addLayout(right);
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(previewBox_, &QCheckBox::toggled, this, [this](bool on) {
        if (preview_) preview_(on ? state_ : start_);
    });

    buildPages();

    connect(list_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* it, int col) {
        if (loading_ || col != 0) return;
        const int kind = it->data(0, Qt::UserRole).toInt(), index = it->data(0, Qt::UserRole + 1).toInt();
        const bool on = it->checkState(0) == Qt::Checked;
        if (kind >= 0 && index < 0 && !on) return;
        skipClick_ = true; // pas de reconstruction de la liste avant la fin du clic (voir plus bas)
        if (kind >= 0) {
            if (index < 0) {
                shown_ = {kind, -1};
                pages_->setCurrentWidget(pageOf_[static_cast<size_t>(kind)]);
                ensure();
            } else {
                state_.style.items[static_cast<size_t>(index)].enabled = on;
                shown_ = {kind, index};
                pages_->setCurrentWidget(pageOf_[static_cast<size_t>(kind)]);
            }
        } else if (kind == -3 || kind == -4) {
            Effect& b = [&]() -> Effect& {
                shown_ = {static_cast<int>(FxKind::BevelEmboss), it->data(0, Qt::UserRole + 1).toInt()};
                return ensure();
            }();
            (kind == -3 ? b.bevelContour : b.texture) = on;
            if (on) b.enabled = true;
            shown_ = {kind == -3 ? kBevelContour : kBevelTexture, shown_.index};
        }
        // La liste est reconstruite après le clic : Qt se sert encore de la ligne cochée (itemClicked) une fois ce
        // signal rendu, la détruire ici le faisait planter
        QTimer::singleShot(0, this, [this] {
            skipClick_ = false;
            rebuildList();
            loadPage();
            changed();
        });
    });
    connect(list_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* it, int col) {
        if (skipClick_) return;
        const int kind = it->data(0, Qt::UserRole).toInt(), index = it->data(0, Qt::UserRole + 1).toInt();
        if (col == 1 && kind >= 0 && multiple(static_cast<FxKind>(kind))) {
            // « + » : une copie de l'effet juste au-dessus ; dix contours et dix ombres portées au plus
            if (full(static_cast<FxKind>(kind), state_.style)) return;
            Effect copy = index >= 0 ? state_.style.items[static_cast<size_t>(index)] : stash_[static_cast<size_t>(kind)];
            copy.enabled = true;
            const size_t at = index >= 0 ? static_cast<size_t>(index) : state_.style.items.size();
            state_.style.items.insert(state_.style.items.begin() + static_cast<std::ptrdiff_t>(at), copy);
            shown_ = {kind, static_cast<int>(at)};
            rebuildList();
            loadPage();
            changed();
            return;
        }
        if (kind == -3 || kind == -4) {
            shown_ = {kind == -3 ? kBevelContour : kBevelTexture, index};
            pages_->setCurrentWidget(pageOf_[static_cast<size_t>(shown_.kind)]);
            loadPage();
            return;
        }
        if (kind == -2) { // Styles : la liste des styles prédéfinis à droite
            shown_ = {kStyles, -1};
            pages_->setCurrentWidget(pageOf_[kStyles]);
            return;
        }
        select(kind, index);
    });
    const auto moveBy = [this](int dir) {
        if (shown_.kind < 0 || shown_.kind >= kBlending || shown_.index < 0) return;
        // Échange avec l'effet du même type voisin
        auto& items = state_.style.items;
        int j = shown_.index + dir;
        while (j >= 0 && j < static_cast<int>(items.size()) && static_cast<int>(items[static_cast<size_t>(j)].kind) != shown_.kind) j += dir;
        if (j < 0 || j >= static_cast<int>(items.size())) return;
        std::swap(items[static_cast<size_t>(j)], items[static_cast<size_t>(shown_.index)]);
        shown_.index = j;
        rebuildList();
        changed();
    };
    connect(up, &QToolButton::clicked, this, [moveBy] { moveBy(-1); });
    connect(down, &QToolButton::clicked, this, [moveBy] { moveBy(1); });
    connect(trash, &QToolButton::clicked, this, [this] {
        if (shown_.kind < 0 || shown_.kind >= kBlending || shown_.index < 0) return;
        const int kind = shown_.kind;
        state_.style.items.erase(state_.style.items.begin() + shown_.index);
        shown_ = {kind, -1};
        for (size_t i = 0; i < state_.style.items.size(); ++i)
            if (static_cast<int>(state_.style.items[i].kind) == kind) {
                shown_.index = static_cast<int>(i);
                break;
            }
        rebuildList();
        loadPage();
        changed();
    });

    rebuildList();
    if (page) showEffect(*page, false);
    else showBlendingOptions();
    updateSwatch();
}

void LayerStyleDialog::rebuildList()
{
    if (skipClick_) return; // reconstruite après le clic en cours
    loading_ = true;
    list_->clear();
    const auto add = [&](const QString& text, int kind, int index, std::optional<bool> checked, QTreeWidgetItem* parent = nullptr) {
        auto* it = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(list_);
        it->setText(0, text);
        it->setData(0, Qt::UserRole, kind);
        it->setData(0, Qt::UserRole + 1, index);
        if (checked) {
            it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
            it->setCheckState(0, *checked ? Qt::Checked : Qt::Unchecked);
            // Nom atténué sans la coche, même choisi, et davantage pour un effet que le calque n'a pas (PhotoCraft #2288)
            if (!*checked) it->setForeground(0, index < 0 ? palette().brush(QPalette::Disabled, QPalette::Text) : palette().brush(QPalette::PlaceholderText));
        }
        if (kind >= 0 && multiple(static_cast<FxKind>(kind))) {
            it->setText(1, QStringLiteral("+"));
            if (full(static_cast<FxKind>(kind), state_.style)) it->setForeground(1, palette().brush(QPalette::Disabled, QPalette::Text));
            it->setToolTip(1, tr("Ajouter une nouvelle occurrence de cet effet"));
        }
        if ((shown_.kind == kind && shown_.index == index) || (kind == -3 && shown_.kind == kBevelContour) || (kind == -4 && shown_.kind == kBevelTexture))
            list_->setCurrentItem(it);
        return it;
    };
    QTreeWidgetItem* styles = add(tr("Styles"), -2, -1, std::nullopt);
    if (shown_.kind == kStyles) list_->setCurrentItem(styles);
    add(tr("Options de fusion"), -1, -1, std::nullopt);
    for (FxKind k : kOrder) {
        const int kind = static_cast<int>(k);
        bool any = false;
        for (size_t i = 0; i < state_.style.items.size(); ++i) {
            const Effect& e = state_.style.items[i];
            if (e.kind != k) continue;
            any = true;
            QTreeWidgetItem* it = add(kindName(k), kind, static_cast<int>(i), e.enabled);
            if (k == FxKind::BevelEmboss) {
                add(tr("Contour"), -3, static_cast<int>(i), e.bevelContour, it);
                add(tr("Texture"), -4, static_cast<int>(i), e.texture, it);
                it->setExpanded(true);
            }
        }
        if (!any) {
            QTreeWidgetItem* it = add(kindName(k), kind, -1, false);
            if (k == FxKind::BevelEmboss) {
                add(tr("Contour"), -3, -1, false, it);
                add(tr("Texture"), -4, -1, false, it);
                it->setExpanded(true);
            }
        }
    }
    loading_ = false;
}

void LayerStyleDialog::select(int kind, int index)
{
    if (kind == -1) {
        showBlendingOptions();
        return;
    }
    shown_ = {kind, index};
    pages_->setCurrentWidget(pageOf_[static_cast<size_t>(kind)]);
    rebuildList();
    loadPage();
}

void LayerStyleDialog::editName(const QString& name)
{
    openedName_ = name;
    name_ = new QLineEdit(name);
    name_->setObjectName(QStringLiteral("layerStyleName"));
    name_->setAccessibleName(tr("Nom :"));
    auto* row = new QHBoxLayout;
    row->addWidget(new QLabel(tr("Nom :")));
    row->addWidget(name_, 1);
    left_->insertLayout(0, row);
}

QString LayerStyleDialog::layerName() const
{
    return !name_ || name_->text().trimmed().isEmpty() || name_->text() == openedName_ ? QString() : name_->text();
}

void LayerStyleDialog::showBlendingOptions()
{
    shown_ = {-1, -1};
    pages_->setCurrentWidget(pageOf_[kBlending]);
    rebuildList();
    loadPage();
}

void LayerStyleDialog::showEffect(FxKind kind, bool check)
{
    int index = -1;
    for (size_t i = 0; i < state_.style.items.size(); ++i)
        if (state_.style.items[i].kind == kind) {
            index = static_cast<int>(i);
            break;
        }
    shown_ = {static_cast<int>(kind), index};
    if (check) {
        Effect& e = ensure();
        e.enabled = true;
        changed();
    }
    select(shown_.kind, shown_.index);
}

Effect* LayerStyleDialog::current()
{
    if (shown_.kind < 0 || shown_.kind == kStyles) return nullptr;
    const int kind = shown_.kind == kBevelContour || shown_.kind == kBevelTexture ? static_cast<int>(FxKind::BevelEmboss) : shown_.kind;
    if (shown_.index >= 0 && shown_.index < static_cast<int>(state_.style.items.size())) return &state_.style.items[static_cast<size_t>(shown_.index)];
    return &stash_[static_cast<size_t>(kind)];
}

Effect& LayerStyleDialog::ensure()
{
    const int kind = shown_.kind == kBevelContour || shown_.kind == kBevelTexture ? static_cast<int>(FxKind::BevelEmboss) : shown_.kind;
    if (shown_.index >= 0 && shown_.index < static_cast<int>(state_.style.items.size())) return state_.style.items[static_cast<size_t>(shown_.index)];
    // Un réglage changé sur un effet absent le coche, comme dans Photoshop ; il prend sa place dans l'ordre de la liste
    Effect e = stash_[static_cast<size_t>(kind)];
    e.enabled = true;
    // Place de l'effet : l'ordre de la liste de Photoshop (Biseautage en haut, Ombre portée en bas)
    const auto rank = [](FxKind k) { return static_cast<int>(std::find(std::begin(kOrder), std::end(kOrder), k) - std::begin(kOrder)); };
    auto& items = state_.style.items;
    size_t at = 0;
    while (at < items.size() && rank(items[at].kind) <= rank(e.kind)) ++at;
    items.insert(items.begin() + static_cast<std::ptrdiff_t>(at), e);
    shown_.index = static_cast<int>(at);
    rebuildList();
    return items[at];
}

void LayerStyleDialog::changed()
{
    if (loading_) return;
    updateSwatch();
    if (preview_ && previewBox_->isChecked()) preview_(state_);
}

void LayerStyleDialog::loadPage()
{
    loading_ = true;
    for (const auto& f : loaders_) f();
    loading_ = false;
    if (pageShown_) pageShown_(draggedKind());
}

FxKind LayerStyleDialog::draggedKind() const
{
    for (const FxKind k : {FxKind::DropShadow, FxKind::InnerShadow, FxKind::Satin, FxKind::GradientOverlay, FxKind::PatternOverlay})
        if (shown_.kind == static_cast<int>(k)) return k;
    return FxKind::Count;
}

// Une ombre ou un satin après un trajet du pointeur : l'effet est à l'opposé de la lumière. Le satin garde la partie entière,
// une ombre l'entier le plus proche (PhotoCraft) ; sans distance, l'angle reste
static void dragOffset(float& angle, float& distance, float angle0, float distance0, QPointF travel, bool satin)
{
    const double a = angle0 * std::numbers::pi / 180;
    const double x = -std::cos(a) * distance0 + travel.x(), y = std::sin(a) * distance0 + travel.y();
    const auto whole = [satin](double v) { return satin ? std::trunc(v + std::copysign(1e-6, v)) : std::round(v); };
    const double d = std::hypot(x, y);
    distance = static_cast<float>(satin ? std::clamp(whole(d), 1.0, 250.0) : std::clamp(whole(d), 0.0, 30000.0));
    angle = d < 0.5 ? angle0 : static_cast<float>(whole(std::atan2(y, -x) * 180 / std::numbers::pi));
}

void LayerStyleDialog::attachImageDrag(std::function<bool()> hand, std::function<void(FxKind)> shown)
{
    pageShown_ = std::move(shown);
    struct Held {
        Effect e;
        float angle = 0;
        QPointF at;
    };
    const auto held = std::make_shared<Held>();
    const auto angle = [this](Effect& e) -> float& { return e.globalLight && e.kind != FxKind::Satin ? state_.light.angle : e.angle; };
    const auto ready = [this, hand = std::move(hand)] {
        const FxKind kind = draggedKind();
        if (kind == FxKind::Count || shown_.index < 0 || shown_.index >= static_cast<int>(state_.style.items.size())) return false;
        if (kind == FxKind::GradientOverlay) return state_.frameW > 0 && state_.frameH > 0;
        return kind != FxKind::PatternOverlay || hand();
    };
    imagepick::attachDrag(this, {ready, [=, this](QPointF at, Qt::KeyboardModifiers) { *held = {*current(), angle(*current()), at}; },
                                 [=, this](QPointF at) {
                                     if (!ready() || at == held->at) return;
                                     const QPointF by = at - held->at;
                                     Effect& e = *current();
                                     const Effect& from = held->e;
                                     if (e.kind == FxKind::PatternOverlay) {
                                         e.phaseX = static_cast<float>(from.phaseX + by.x());
                                         e.phaseY = static_cast<float>(from.phaseY + by.y());
                                     } else if (e.kind == FxKind::GradientOverlay) {
                                         const auto moved = [](double v) { return static_cast<float>(std::clamp(std::round(v * 1000) / 1000, -100.0, 100.0)); };
                                         e.gradient.offsetX = moved(from.gradient.offsetX + by.x() / state_.frameW);
                                         e.gradient.offsetY = moved(from.gradient.offsetY + by.y() / state_.frameH);
                                     } else {
                                         dragOffset(angle(e), e.distance, held->angle, from.distance, by, e.kind == FxKind::Satin);
                                     }
                                     loadPage(); // les champs suivent
                                     changed();
                                 },
                                 nullptr});
}

void LayerStyleDialog::updateSwatch()
{
    // Un carré gris clair avec le style, sur blanc, comme l'aperçu de Photoshop
    constexpr int S = 64;
    std::vector<uint8_t> content(S * S * 4, 0), out(S * S * 4, 255);
    for (int y = 18; y < 46; ++y)
        for (int x = 18; x < 46; ++x) {
            uint8_t* p = content.data() + (y * S + x) * 4;
            p[0] = p[1] = p[2] = 200;
            p[3] = 255;
        }
    img::LayerStyle st = state_.style;
    for (img::Effect& e : st.items) {
        e.size = std::min(e.size, 8.f);
        e.distance = std::min(e.distance, 6.f);
    }
    if (st.active())
        img::compositeWithEffects(st, state_.light, state_.blend, static_cast<uint8_t>(state_.opacity * 255 / 100), static_cast<uint8_t>(state_.fill * 255 / 100),
                                  content.data(), {0, 0, S, S}, {18, 18, 28, 28}, {0, 0, S, S}, out.data(), S * 4, {0, 0, S, S});
    else { // sans effet, le carré suit quand même le Fond et l'opacité (PhotoCraft 2533be670e)
        const double shown = state_.opacity / 100.0 * state_.fill / 100.0;
        for (int i = 0; i < S * S; ++i)
            if (content[i * 4 + 3])
                for (int c = 0; c < 3; ++c) out[i * 4 + c] = static_cast<uint8_t>(std::lround(255 + (content[i * 4 + c] - 255) * shown));
    }
    const QImage im(out.data(), S, S, S * 4, QImage::Format_RGBA8888_Premultiplied);
    swatch_->setPixmap(QPixmap::fromImage(im.copy()));
}

// Plages de fusion par courbes (core/blendcurves.h) : la courbe d'une couche, de ce calque ou de ce qui est dessous
void LayerStyleDialog::blendCurves(QGridLayout* g, const QStringList& modeChannels)
{
    const img::ColorMode family = img::blendCurveFamily(state_.mode);
    auto* channel = new QComboBox;
    channel->setObjectName(QStringLiteral("styleCurveChannel"));
    channel->addItem(tr("Ensemble"));
    for (int c = 0; c < std::min<int>(img::blendCurveChannels(family), static_cast<int>(modeChannels.size())); ++c) channel->addItem(modeChannels[c]);
    channel->setEnabled(channel->count() > 1);
    auto* source = new QComboBox;
    source->setObjectName(QStringLiteral("styleCurveSource"));
    source->addItems({tr("Ce calque"), tr("Calque sous-jacent")});
    auto* lines = new QCheckBox(tr("Lignes droites"));
    lines->setObjectName(QStringLiteral("styleCurveLines"));
    lines->setToolTip(tr("Relie les points par des lignes droites plutôt que par une courbe lisse"));
    auto* reset = new QPushButton(tr("Réinitialiser la courbe"));
    reset->setObjectName(QStringLiteral("styleCurveReset"));
    auto* resetAll = new QPushButton(tr("Tout réinitialiser"));
    resetAll->setObjectName(QStringLiteral("styleCurveResetAll"));
    for (QPushButton* b : {reset, resetAll}) b->setAutoDefault(false);
    // La courbe montrée ; rien pour une couche d'un autre mode, qui n'agit pas ici
    const auto current = [this, family, channel, source] {
        const img::BlendCurveSet& set = state_.advanced.curves.set();
        const auto c = static_cast<size_t>(channel->currentIndex());
        return c > 0 && set.mode != family ? img::BlendCurve{} : set.curves[c][static_cast<size_t>(source->currentIndex())];
    };
    const auto buttons = [this, reset, resetAll, current] {
        reset->setEnabled(!current().points.empty());
        resetAll->setEnabled(static_cast<bool>(state_.advanced.curves));
    };
    auto place = std::make_shared<CurveEditor*>(nullptr);
    const auto store = [this, family, channel, source, lines, place, buttons] {
        if (loading_) return;
        img::BlendCurveSet set = state_.advanced.curves.set();
        if (set.mode != family) { // des couches d'un autre mode, qui n'agissent pas ici
            for (size_t c = 1; c < set.curves.size(); ++c) set.curves[c] = {};
            set.mode = family;
        }
        set.curves[static_cast<size_t>(channel->currentIndex())][static_cast<size_t>(source->currentIndex())] = {(*place)->points(), lines->isChecked()};
        if (!set.valid()) return;
        state_.advanced.curves = img::BlendCurves(std::move(set));
        buttons();
        changed();
    };
    auto* editor = *place = new CurveEditor(store);
    editor->setObjectName(QStringLiteral("styleCurveEditor"));
    editor->setAccessibleName(tr("Courbe de fusion"));
    editor->setToolTip(tr("De gauche à droite : la valeur de l'image, du noir au blanc ou de l'absence d'encre à l'encre pleine. De bas en haut : la part gardée de "
                          "l'opacité du calque. Un clic ajoute un point ; tiré hors du cadre, il disparaît"));
    const auto refresh = [lines, editor, current, buttons] {
        const img::BlendCurve curve = current();
        const QSignalBlocker block(lines);
        lines->setChecked(curve.linear);
        editor->setWeights(curve.linear);
        editor->setPoints(curve.points.empty() ? img::CurvePoints{{0.f, 1.f}, {1.f, 1.f}} : curve.points);
        buttons();
    };
    connect(channel, &QComboBox::currentIndexChanged, this, refresh);
    connect(source, &QComboBox::currentIndexChanged, this, refresh);
    connect(lines, &QCheckBox::toggled, this, [editor, store](bool on) {
        editor->setWeights(on);
        store();
    });
    connect(reset, &QPushButton::clicked, this, [this, channel, source, refresh] {
        img::BlendCurveSet set = state_.advanced.curves.set();
        set.curves[static_cast<size_t>(channel->currentIndex())][static_cast<size_t>(source->currentIndex())] = {};
        state_.advanced.curves = img::BlendCurves(std::move(set));
        refresh();
        changed();
    });
    connect(resetAll, &QPushButton::clicked, this, [this, refresh] {
        state_.advanced.curves = {};
        refresh();
        changed();
    });
    loaders_.push_back(refresh);
    // Plus petite que dans les Courbes : la boîte tient sur un écran bas
    editor->setFixedSize(170, 170);
    auto* choice = new QHBoxLayout;
    const std::pair<QString, QWidget*> boxes[] = {{tr("Couche :"), channel}, {tr("Selon :"), source}};
    for (const auto& [text, box] : boxes) {
        auto* label = new QLabel(text);
        label->setBuddy(box);
        choice->addWidget(label);
        choice->addWidget(box, 1);
    }
    auto* side = new QVBoxLayout;
    side->addStretch();
    for (QWidget* one : std::initializer_list<QWidget*>{lines, reset, resetAll}) side->addWidget(one);
    side->addStretch();
    g->addLayout(choice, 0, 0, 1, 3);
    g->addWidget(editor, 1, 0);
    g->addLayout(side, 1, 1);
    g->setColumnStretch(1, 0);
    g->setColumnStretch(2, 1);
}

void LayerStyleDialog::buildPages()
{
    // Constructeurs de commandes : chacune lit l'effet choisi (loaders_) et l'écrit quand on la change
    using FloatRef = std::function<float&(Effect&)>;
    const auto page = [this](int index, const QString& title) {
        auto* w = new QWidget;
        auto* v = new QVBoxLayout(w);
        v->setContentsMargins(0, 0, 0, 0);
        auto* head = new QLabel(QStringLiteral("<b>%1</b>").arg(title));
        v->addWidget(head);
        pages_->addWidget(w);
        pageOf_[static_cast<size_t>(index)] = w;
        return v;
    };
    const auto group = [](QVBoxLayout* v, const QString& title) {
        auto* box = new QGroupBox(title);
        auto* g = new QGridLayout(box);
        g->setColumnStretch(1, 1);
        v->addWidget(box);
        return g;
    };
    const auto edited = [this](const std::function<void(Effect&)>& set) {
        if (loading_) return;
        set(ensure());
        changed();
    };
    // Champ : un nombre hors plage donne le plus proche, une alerte au nom de la boîte le dit et rend le curseur au champ ; une
    // fraction s'arrondit (PhotoCraft #14842, #14854)
    const auto number = [title = windowTitle()] {
        QDoubleSpinBox* f = AdjustDialog::numberField();
        f->setDecimals(0);
        f->setProperty("rangeAlert", title);
        f->setProperty("holdsEnter", true);
        f->setProperty("roundsTyped", true);
        return f;
    };
    // Curseur et champ : valeur = champ × scale (pourcentages : scale 0,01)
    const auto slider = [this, edited, number](QGridLayout* g, const QString& label, double min, double max, const QString& unit, FloatRef ref, double scale = 1,
                                       const char* name = nullptr, double typedMax = 0) {
        const int row = g->rowCount();
        auto* s = new ScaledSlider(TrackScale::Linear);
        s->setRange(static_cast<int>(min), static_cast<int>(max));
        QDoubleSpinBox* f = number();
        f->setRange(min, std::max(max, typedMax)); // la saisie peut dépasser la piste
        f->setMaximumWidth(70);
        if (name) {
            f->setObjectName(QLatin1String(name));
            s->setObjectName(QLatin1String(name) + QStringLiteral("Slider"));
        }
        g->addWidget(new QLabel(label), row, 0);
        g->addWidget(s, row, 1);
        g->addWidget(f, row, 2);
        g->addWidget(new QLabel(unit), row, 3);
        connect(s, &QSlider::valueChanged, f, [f](int v) { f->setValue(v); });
        connect(f, &QDoubleSpinBox::valueChanged, s, [s](double v) {
            const QSignalBlocker b(s);
            s->setValue(static_cast<int>(std::lround(v)));
        });
        connect(f, &QDoubleSpinBox::valueChanged, this, [edited, ref, scale](double v) { edited([&](Effect& e) { ref(e) = static_cast<float>(v * scale); }); });
        loaders_.push_back([this, f, s, ref, scale] {
            if (Effect* e = current()) {
                const QSignalBlocker b(s);
                f->setValue(ref(*e) / scale);
                s->setValue(static_cast<int>(std::lround(ref(*e) / scale)));
            }
        });
        return f;
    };
    const auto colorButton = [this, edited](std::function<std::array<float, 3>&(Effect&)> ref, const char* name = nullptr) {
        auto* b = new QToolButton;
        b->setToolTip(tr("Définir la couleur"));
        b->setIconSize({36, 18});
        if (name) b->setObjectName(QLatin1String(name));
        connect(b, &QToolButton::clicked, this, [this, b, ref, edited] {
            Effect* e = current();
            // L'image et la pastille suivent le sélecteur ; la couleur d'avant revient à l'identique (PhotoCraft #9886)
            const std::array<float, 3> before = e ? ref(*e) : std::array<float, 3>{};
            const QColor start = e ? toQColor(before) : QColor(Qt::black);
            const auto show = [&](const QColor& c) {
                if (current()) edited([&](Effect& x) { ref(x) = c == start ? before : fromQColor(c); });
                b->setIcon(swatchIcon(c));
            };
            const QColor c = ColorPickerDialog::getColor(start, this, tr("Sélecteur de couleurs"), show);
            if (!c.isValid()) return;
            edited([&](Effect& x) { ref(x) = fromQColor(c); });
            b->setIcon(swatchIcon(c));
        });
        loaders_.push_back([this, b, ref] {
            if (Effect* e = current()) b->setIcon(swatchIcon(toQColor(ref(*e))));
        });
        return b;
    };
    const auto modeRow = [this, edited, colorButton](QGridLayout* g, const QString& label, std::function<img::BlendMode&(Effect&)> ref,
                                                    std::function<std::array<float, 3>&(Effect&)> color) {
        const int row = g->rowCount();
        auto* c = new QComboBox;
        fillBlendModes(c);
        g->addWidget(new QLabel(label), row, 0);
        g->addWidget(c, row, 1);
        if (color) g->addWidget(colorButton(color), row, 2, 1, 2);
        connect(c, &QComboBox::currentIndexChanged, this, [c, ref, edited] { edited([&](Effect& e) { ref(e) = blendModeOf(c); }); });
        loaders_.push_back([this, c, ref] {
            if (Effect* e = current()) selectBlendMode(c, ref(*e));
        });
    };
    const auto check = [this, edited](const QString& label, std::function<bool&(Effect&)> ref, const char* name = nullptr) {
        auto* c = new QCheckBox(label);
        if (name) c->setObjectName(QLatin1String(name));
        connect(c, &QCheckBox::toggled, this, [ref, edited](bool on) { edited([&](Effect& e) { ref(e) = on; }); });
        loaders_.push_back([this, c, ref] {
            if (Effect* e = current()) c->setChecked(ref(*e));
        });
        return c;
    };
    const auto combo = [this, edited](QGridLayout* g, const QString& label, const QStringList& items, std::function<int(const Effect&)> get,
                                      std::function<void(Effect&, int)> set, const char* name = nullptr) {
        const int row = g->rowCount();
        auto* c = new QComboBox;
        c->addItems(items);
        if (name) c->setObjectName(QLatin1String(name));
        g->addWidget(new QLabel(label), row, 0);
        g->addWidget(c, row, 1);
        connect(c, &QComboBox::currentIndexChanged, this, [set, edited](int i) { edited([&](Effect& e) { set(e, i); }); });
        loaders_.push_back([this, c, get] {
            if (Effect* e = current()) c->setCurrentIndex(get(*e));
        });
        return c;
    };
    // Angle : le cadran, le champ et « Utiliser l'éclairage global » (l'angle global change alors pour tous)
    // typed : une ombre accepte −360 à 360 au clavier, ramené entre −180 et 180 (200 devient −160, PhotoCraft)
    const auto angleRow = [this, edited, number](QGridLayout* g, bool global, bool typed = false) {
        const int row = g->rowCount();
        auto* dial = new AngleDial;
        QDoubleSpinBox* f = number();
        f->setRange(typed ? -360 : -180, typed ? 360 : 180);
        if (typed) connect(f, &QDoubleSpinBox::editingFinished, f, [f] { f->setValue(f->value() - 360 * std::round(f->value() / 360 * 0.9999)); });
        f->setSuffix(QStringLiteral(" °"));
        f->setObjectName(QStringLiteral("effectAngle"));
        auto* line = new QHBoxLayout;
        line->addWidget(dial);
        line->addWidget(f);
        QCheckBox* use = nullptr;
        if (global) {
            use = new QCheckBox(tr("Utiliser l'éclairage global"));
            use->setObjectName(QStringLiteral("useGlobalLight"));
            line->addWidget(use);
        }
        line->addStretch();
        g->addWidget(new QLabel(tr("Angle :")), row, 0);
        g->addLayout(line, row, 1, 1, 3);
        const auto angle = [this](Effect& e) -> float& { return e.globalLight && e.kind != FxKind::Satin ? state_.light.angle : e.angle; };
        connect(dial, &AngleDial::moved, f, &QDoubleSpinBox::setValue);
        connect(f, &QDoubleSpinBox::valueChanged, this, [dial, angle, edited](double v) {
            dial->setAngle(v);
            edited([&](Effect& e) { angle(e) = static_cast<float>(v); });
        });
        if (use) connect(use, &QCheckBox::toggled, this, [edited, this, f](bool on) {
                edited([&](Effect& e) { e.globalLight = on; });
                loadPage();
                (void)f;
            });
        loaders_.push_back([this, f, dial, use, angle] {
            Effect* e = current();
            if (!e) return;
            f->setValue(angle(*e));
            dial->setAngle(angle(*e));
            if (use) use->setChecked(e->globalLight);
        });
    };
    const auto contourRow = [this, edited](QGridLayout* g, const QString& label, std::function<img::FxContour&(Effect&)> ref, std::function<bool&(Effect&)> aa) {
        const int row = g->rowCount();
        auto* c = new QComboBox;
        c->setIconSize({28, 28});
        c->setObjectName(QStringLiteral("effectContour"));
        auto* line = new QHBoxLayout;
        line->addWidget(c);
        auto* modify = new QToolButton;
        modify->setObjectName(QStringLiteral("effectContourEdit"));
        modify->setIcon(icons::get(QStringLiteral("spline")));
        modify->setToolTip(tr("Modifier le contour…"));
        modify->setAccessibleName(tr("Modifier le contour…"));
        line->addWidget(modify);
        if (aa) {
            auto* box = new QCheckBox(tr("Lissé"));
            line->addWidget(box);
            connect(box, &QCheckBox::toggled, this, [aa, edited](bool on) { edited([&](Effect& e) { aa(e) = on; }); });
            loaders_.push_back([this, box, aa] {
                if (Effect* e = current()) box->setChecked(aa(*e));
            });
        }
        line->addStretch();
        g->addWidget(new QLabel(label), row, 0);
        g->addLayout(line, row, 1, 1, 3);
        connect(c, &QComboBox::currentIndexChanged, this, [ref, edited](int i) {
            const std::vector<img::FxContour> contours = ContourLibrary::instance().all();
            if (i >= 0 && i < static_cast<int>(contours.size())) edited([&](Effect& e) { ref(e) = contours[static_cast<size_t>(i)]; });
        });
        const auto select = [this, c, ref] {
            const QSignalBlocker quiet(c);
            const std::vector<img::FxContour> contours = ContourLibrary::instance().all();
            c->clear();
            for (const img::FxContour& k : contours) c->addItem(contourIcon(k), QString::fromStdString(k.name));
            const Effect* e = current();
            if (!e) return;
            // Reconnu par sa courbe (le nom enregistré dépend de la langue de l'interface) ; sinon une ligne à lui, à la fin
            const img::FxContour& now = ref(const_cast<Effect&>(*e));
            int found = static_cast<int>(contours.size());
            for (size_t i = 0; i < contours.size(); ++i)
                if (contours[i].linear() ? now.linear() : contours[i].sameCurve(now)) {
                    found = static_cast<int>(i);
                    break;
                }
            if (found == static_cast<int>(contours.size())) c->addItem(contourIcon(now), QString::fromStdString(now.name));
            c->setCurrentIndex(found);
        };
        select();
        loaders_.push_back(select);
        connect(&ContourLibrary::instance(), &ContourLibrary::changed, c, select);
        connect(modify, &QToolButton::clicked, this, [this, ref, edited, select] {
            Effect* e = current();
            if (!e) return;
            img::FxContour contour = ref(*e);
            const img::FxContour before = contour;
            const auto put = [ref, edited, select](const img::FxContour& now) {
                edited([&](Effect& x) { ref(x) = now; });
                select();
            };
            if (!editContour(this, contour, put)) put(before);
        });
    };
    // Dégradé : l'aperçu ouvre l'éditeur de dégradé (l'effet suit en direct), la flèche les dégradés prédéfinis,
    // comme Photoshop
    // Sans grille (g nul), seulement le bouton, que l'appelant place lui-même
    // overlay : le dégradé d'usine de l'Incrustation, « Gris, blanc », vient avant les dossiers (PhotoCraft #16710, #14911)
    const auto gradientRow = [this, edited](QGridLayout* g, bool overlay = false) {
        const int row = g ? g->rowCount() : 0;
        auto* b = new QToolButton;
        b->setObjectName(QStringLiteral("effectGradient"));
        b->setIconSize({90, 16});
        b->setPopupMode(QToolButton::MenuButtonPopup);
        b->setToolTip(tr("Cliquez pour modifier le dégradé"));
        auto* menu = new QMenu(b);
        auto* picker = new GradientPicker;
        picker->setMinimumSize(260, 300);
        // Nouveau, Supprimer, Ajouter les dégradés par défaut et Importer sous une roue dentée (PhotoCraft #14911)
        auto* box = new GradientPickerBox(picker, menu, QStringLiteral("styleGradientView"), overlay ? QStringLiteral("overlayGradient") : QStringLiteral("styleGradient"), [this, menu, picker] {
            const Effect* e = current();
            if (!e) return;
            const img::GradientPreset made = img::fillGradientPreset(e->gradient);
            menu->close();
            bool ok = false;
            const QString name = QInputDialog::getText(this, tr("Nom du dégradé"), tr("Nom :"), QLineEdit::Normal, tr("Personnalisé"), &ok);
            if (ok && !name.trimmed().isEmpty()) picker->showPreset(GradientStore::instance().add(made, name));
        });
        auto* action = new QWidgetAction(menu);
        action->setDefaultWidget(box);
        menu->addAction(action);
        b->setMenu(menu);
        if (g) {
            g->addWidget(new QLabel(tr("Dégradé :")), row, 0);
            g->addWidget(b, row, 1);
        }
        const auto take = [edited](const img::GradientPreset& p) {
            edited([&](Effect& e) {
                // Les effets gardent des couleurs : premier plan noir, arrière-plan blanc (les dégradés prédéfinis
                // de Photoshop dans cette boîte). Points médians et transparence viennent avec elles (PhotoCraft #14911)
                img::setFillGradient(e.gradient, p, {0, 0, 0}, {1, 1, 1});
            });
        };
        connect(picker, &GradientPicker::chosen, this, [take, menu](const img::GradientPreset& p) {
            take(p);
            menu->close();
        });
        const QString factoryName = tr("Gris, blanc");
        if (overlay) {
            const img::GradientPreset factory = img::fillGradientPreset(img::defaultEffect(FxKind::GradientOverlay).gradient);
            auto* first = new QAction(gradientPresetIcon(img::resolveGradient(factory, {0, 0, 0}, {1, 1, 1}, img::GradientMethod::Classic), {90, 16}), factoryName, menu);
            first->setObjectName(QStringLiteral("overlayFactoryGradient"));
            menu->insertAction(action, first);
            connect(first, &QAction::triggered, this, [take, factory] { take(factory); });
        }
        connect(b, &QToolButton::clicked, this, [this, take, overlay, factoryName] {
            Effect* e = current();
            if (!e) return;
            img::GradientPreset p = img::fillGradientPreset(e->gradient);
            p.name = (overlay && e->gradient.stops == img::defaultEffect(FxKind::GradientOverlay).gradient.stops ? factoryName : tr("Personnalisé")).toStdString();
            const img::FillContent before = e->gradient;
            if (!editGradient(this, p, Qt::black, Qt::white, e->gradient.method, take)) {
                if (Effect* again = current()) again->gradient = before;
                changed();
                loadPage();
            }
        });
        loaders_.push_back([this, b] {
            Effect* e = current();
            if (!e) return;
            b->setIcon(gradientPresetIcon(img::resolveGradient(img::fillGradientPreset(e->gradient), {0, 0, 0}, {1, 1, 1}, e->gradient.method), {90, 16}));
        });
        return b;
    };
    const auto patternRow = [this, edited](QGridLayout* g, bool overlay = false) {
        const int row = g->rowCount();
        auto* c = new QComboBox;
        // La page Incrustation montre son motif en 60 × 60 ; la liste a ses propres vues (PhotoCraft #16974)
        c->setIconSize(overlay ? QSize(60, 60) : QSize(24, 24));
        PatternRows* rows = nullptr;
        if (overlay) {
            auto* view = new QListView;
            c->setView(view); // la liste déroulante le prend
            auto* delegate = new PatternRows(view);
            view->setItemDelegate(delegate);
            delegate->show(patternView);
            rows = delegate;
        }
        c->setObjectName(QStringLiteral("effectPattern"));
        g->addWidget(new QLabel(tr("Motif :")), row, 0);
        g->addWidget(c, row, 1);
        connect(c, &QComboBox::currentIndexChanged, this, [edited](int i) {
            const auto all = flatPatterns();
            if (i >= 0 && i < static_cast<int>(all.size())) edited([&](Effect& e) { e.pattern = *all[static_cast<size_t>(i)]; });
        });
        // Un même nom peut désigner deux motifs. Celui du calque peut aussi avoir changé de nom dans la bibliothèque.
        const auto select = [this, c] {
            const Effect* e = current();
            if (!e) return;
            const QSignalBlocker block(c);
            if (c->count() && !c->itemData(c->count() - 1).isValid()) c->removeItem(c->count() - 1);
            int i = e->pattern.id.empty() ? c->findText(QString::fromStdString(e->pattern.name)) : c->findData(QString::fromStdString(e->pattern.id));
            if (i < 0 && e->pattern.valid()) {
                // Le calque conserve sa propre copie quand le motif disparaît de la bibliothèque.
                i = c->count();
                c->addItem(patternIcon(e->pattern, c->iconSize()), QString::fromStdString(e->pattern.name));
            }
            c->setCurrentIndex(i);
        };
        const auto refill = [c, select] {
            const QSignalBlocker block(c);
            c->clear();
            for (const img::Pattern* p : flatPatterns()) c->addItem(patternIcon(*p, c->iconSize()), QString::fromStdString(p->name), QString::fromStdString(p->id));
            select();
        };
        refill();
        connect(&PatternLibrary::instance(), &PatternLibrary::changed, c, refill);
        loaders_.push_back(select);
        if (!overlay) return;

        auto* gear = new QToolButton;
        gear->setIcon(icons::get(QStringLiteral("settings")));
        gear->setToolTip(tr("Options du motif"));
        gear->setPopupMode(QToolButton::InstantPopup);
        g->addWidget(gear, row, 2);
        auto* menu = new QMenu(gear);
        gear->setMenu(menu);
        // Le motif montré entre dans la bibliothèque sous un nouveau nom
        auto* create = menu->addAction(tr("Nouveau motif…"), this, [this] {
            const Effect* e = current();
            if (!showsPattern() || !e || !e->pattern.valid()) return;
            img::Pattern made = e->pattern;
            bool ok = false;
            const QString name = QInputDialog::getText(this, tr("Nouveau motif"), tr("Nom :"), QLineEdit::Normal, QString::fromStdString(made.name), &ok).trimmed();
            if (!ok || name.isEmpty()) return;
            made.name = name.toStdString();
            PatternLibrary::instance().add(std::move(made));
        });
        create->setObjectName(QStringLiteral("overlayPatternNew"));
        auto* rename = menu->addAction(tr("Renommer le motif…"), this, [this, c] {
            const int index = c->currentIndex();
            if (!showsPattern() || !c->currentData().isValid()) return;
            const QVariant id = c->currentData();
            bool ok = false;
            const QString name = QInputDialog::getText(this, tr("Renommer le motif"), tr("Nom :"), QLineEdit::Normal, c->currentText(), &ok);
            if (ok && c->itemData(index) == id) PatternLibrary::instance().rename(index, name);
        });
        rename->setObjectName(QStringLiteral("overlayPatternRename"));
        auto* remove = menu->addAction(tr("Supprimer le motif…"), this, [this, c] {
            const auto all = flatPatterns();
            const int index = c->currentIndex();
            if (!showsPattern() || index < 0 || index >= static_cast<int>(all.size())) return;
            const img::Pattern chosen = *all[static_cast<size_t>(index)];
            QMessageBox ask(QMessageBox::Warning, tr("Supprimer le motif"), tr("Supprimer le motif « %1 » ?").arg(QString::fromStdString(chosen.name)),
                            QMessageBox::Ok | QMessageBox::Cancel, this);
            ask.setTextFormat(Qt::PlainText);
            ask.setDefaultButton(QMessageBox::Ok);
            connect(this, &QDialog::finished, &ask, &QDialog::reject);
            if (ask.exec() != QMessageBox::Ok) return;
            // Une autre fenêtre a pu modifier la bibliothèque pendant la question. Ne jamais effacer le remplaçant.
            const auto now = flatPatterns();
            const auto it = std::ranges::find_if(now, [&](const img::Pattern* p) {
                return p->id == chosen.id && p->name == chosen.name && p->width == chosen.width && p->height == chosen.height &&
                       p->rgba == chosen.rgba && p->exact == chosen.exact && p->table == chosen.table;
            });
            if (it == now.end()) {
                QMessageBox::warning(this, tr("Supprimer le motif"), tr("Le motif a changé. Sélectionnez-le à nouveau pour le supprimer."));
                return;
            }
            const bool embedded = std::ranges::any_of(start_.style.items, [&](const Effect& original) {
                return original.kind == FxKind::PatternOverlay && original.pattern.id == chosen.id;
            });
            const bool replace = !embedded && showsPattern() && c->currentData().toString().toStdString() == chosen.id;
            PatternLibrary::instance().remove(static_cast<int>(it - now.begin()));
            if (replace) {
                const auto left = flatPatterns();
                current()->pattern = left.empty() ? img::Pattern{} : *left.front();
                loadPage();
                changed();
            }
        });
        remove->setObjectName(QStringLiteral("overlayPatternDelete"));
        menu->addSeparator();
        auto* looks = new QActionGroup(menu);
        const QString lookNames[] = {tr("Texte seul"), tr("Petite vignette"), tr("Grande vignette"), tr("Petite liste"), tr("Grande liste")};
        for (int k = 0; k < 5; ++k) {
            auto* look = menu->addAction(lookNames[k], this, [k, rows] {
                patternView = k;
                rows->show(k);
            });
            look->setObjectName(QStringLiteral("overlayPatternView%1").arg(k));
            look->setCheckable(true);
            look->setChecked(k == patternView);
            looks->addAction(look);
        }
        menu->addSeparator();
        menu->addAction(tr("Ajouter les motifs par défaut"), this, [] { PatternLibrary::instance().appendDefaults(); })->setObjectName(QStringLiteral("overlayPatternDefaults"));
        menu->addAction(tr("Importer des motifs…"), this, [this] { PatternLibrary::instance().askImport(this); });
        auto* save = menu->addAction(tr("Exporter le motif sélectionné…"), this, [this, c] {
            if (c->currentData().isValid()) PatternLibrary::instance().askExport(this, {c->currentIndex()});
        });
        connect(menu, &QMenu::aboutToShow, menu, [this, c, create, rename, remove, save] {
            const Effect* e = current();
            create->setEnabled(e && e->pattern.valid());
            for (QAction* a : {rename, remove, save}) a->setEnabled(c->currentData().isValid());
        });
    };
    const auto gradientMethod = [&](QGridLayout* g, const char* name) {
        // Méthode, dans l'ordre de la liste de Photoshop
        static constexpr img::GradientMethod methods[] = {img::GradientMethod::Perceptual, img::GradientMethod::Linear, img::GradientMethod::Classic,
                                                          img::GradientMethod::Smooth};
        combo(
            g, tr("Méthode :"), {tr("Perceptive"), tr("Linéaire"), tr("Classique"), tr("Lisse")},
            [](const Effect& e) {
                for (int k = 0; k < 4; ++k)
                    if (methods[k] == e.gradient.method) return k;
                return 2;
            },
            [](Effect& e, int i) { e.gradient.method = methods[std::clamp(i, 0, 3)]; }, name);
    };
    const QStringList gradientStyles{tr("Linéaire"), tr("Radial"), tr("Incliné"), tr("Réfléchi"), tr("Losange")};
    const auto gradientType = [](img::GradientType t) {
        switch (t) {
        case img::GradientType::Linear: return 0;
        case img::GradientType::Radial: return 1;
        case img::GradientType::Angle: return 2;
        case img::GradientType::Reflected: return 3;
        case img::GradientType::Diamond: return 4;
        }
        return 0;
    };
    const img::GradientType types[] = {img::GradientType::Linear, img::GradientType::Radial, img::GradientType::Angle, img::GradientType::Reflected,
                                       img::GradientType::Diamond};
    // Les réglages du dernier OK passent avant les préférences.
    const QSettings settings;
    // Une nouvelle lueur externe repart des valeurs d'usine après un redémarrage ; Rétablir lit toujours la préférence (#14945).
    for (size_t k = 0; k < stash_.size(); ++k)
        if (static_cast<FxKind>(k) == FxKind::OuterGlow) continue;
        else if (auto effect = readEffectDefault(settings, static_cast<FxKind>(k))) stash_[k] = std::move(*effect);
    for (size_t k = 0; k < lastEffects.size(); ++k)
        if (lastEffects[k]) stash_[k] = *lastEffects[k];
        else if (const auto kind = static_cast<FxKind>(k); savedBetweenRuns(kind))
            if (auto effect = readEffect(settings, lastEffectKey(kind), kind)) stash_[k] = std::move(*effect);
    const auto defaults = [this, edited](QVBoxLayout* v) {
        auto* line = new QHBoxLayout;
        auto* set = new QPushButton(tr("Définir par défaut"));
        auto* reset = new QPushButton(tr("Rétablir les valeurs par défaut"));
        set->setObjectName(QStringLiteral("styleMakeDefault"));
        reset->setObjectName(QStringLiteral("styleResetDefault"));
        line->addStretch();
        line->addWidget(set);
        line->addWidget(reset);
        line->addStretch();
        v->addLayout(line);
        v->addStretch();
        connect(set, &QPushButton::clicked, this, [this] {
            if (Effect* e = current()) {
                QSettings().setValue(defaultEffectKey(e->kind), effectBytes(*e));
                // Choix plus récent que le dernier OK pour un nouvel effet de ces genres
                const auto k = static_cast<size_t>(e->kind);
                stash_[k] = *e;
                if (e->kind == FxKind::OuterGlow || e->kind == FxKind::BevelEmboss) setLastEffect(e->kind, *e);
                else if (e->kind == FxKind::ColorOverlay || e->kind == FxKind::InnerShadow || e->kind == FxKind::Stroke || e->kind == FxKind::Satin)
                    setLastEffect(e->kind, std::nullopt);
            }
        });
        connect(reset, &QPushButton::clicked, this, [this, edited] {
            Effect* e = current();
            if (!e) return;
            const FxKind k = e->kind;
            edited([&](Effect& x) {
                const Effect was = x;
                const auto mine = readEffectDefault(QSettings(), k);
                x = mine.value_or(img::defaultEffect(k));
                x.enabled = was.enabled;
                x.loaded = was.loaded;
                if (mine) return; // le décalage de motif enregistré, déjà dans le repère de sa case Lier
                const bool link = x.link;
                x.link = was.link, x.phaseX = was.phaseX, x.phaseY = was.phaseY;
                setLink(x, link);
            });
            loadPage();
        });
    };

    // --- Styles : un clic remplace les effets et les options de fusion par ceux du style (Maj : les ajoute)
    {
        QVBoxLayout* v = page(kStyles, tr("Styles"));
        auto* picker = new StylePicker(nullptr, false);
        picker->setObjectName(QStringLiteral("dialogStyles"));
        v->addWidget(picker, 1);
        connect(picker, &StylePicker::chosen, this, [this](const img::StylePreset& preset, bool add) {
            img::Layer l;
            if (!state_.style.items.empty()) l.style = std::make_shared<const img::LayerStyle>(state_.style);
            l.blend = state_.blend;
            l.fillOpacity = static_cast<uint8_t>(state_.fill * 255 / 100);
            l.opacity = static_cast<uint8_t>(state_.opacity * 255 / 100);
            img::applyStylePreset(l, preset, add);
            state_.style = l.style ? *l.style : img::LayerStyle{};
            markLoaded();
            state_.blend = l.blend;
            state_.fill = (l.fillOpacity * 100 + 127) / 255;
            state_.opacity = (l.opacity * 100 + 127) / 255;
            rebuildList();
            changed();
        });
        connect(picker, &StylePicker::clearRequested, this, [this] {
            state_.style.items.clear();
            rebuildList();
            changed();
        });
    }

    // --- Options de fusion
    {
        QVBoxLayout* v = page(kBlending, tr("Options de fusion"));
        QGridLayout* g = group(v, tr("Options de fusion générales"));
        auto* mode = new QComboBox;
        mode->setObjectName(QStringLiteral("styleBlend"));
        fillBlendModes(mode);
        if (group_) setPassThroughOffered(mode, true);
        g->addWidget(new QLabel(tr("Mode de fusion :")), 0, 0);
        g->addWidget(mode, 0, 1);
        const auto percent = [&](QGridLayout* grid, const QString& label, int* value, const char* name) {
            const int row = grid->rowCount();
            auto* s = new QSlider(Qt::Horizontal);
            s->setRange(0, 100);
            QDoubleSpinBox* f = number();
            f->setRange(0, 100);
            // L'opacité le dit aussi quand on la vide ; celle du fond se borne sans rien dire
            f->setProperty(value == &state_.opacity ? "emptyAlert" : "quietRange", true);
            f->setObjectName(QLatin1String(name));
            grid->addWidget(new QLabel(label), row, 0);
            grid->addWidget(s, row, 1);
            grid->addWidget(f, row, 2);
            grid->addWidget(new QLabel(QStringLiteral("%")), row, 3);
            connect(s, &QSlider::valueChanged, f, [f](int x) { f->setValue(x); });
            connect(f, &QDoubleSpinBox::valueChanged, this, [this, s, value](double x) {
                const QSignalBlocker b(s);
                s->setValue(static_cast<int>(x));
                if (loading_) return;
                *value = static_cast<int>(x);
                changed();
            });
            loaders_.push_back([f, s, value] {
                const QSignalBlocker b(s);
                f->setValue(*value);
                s->setValue(*value);
            });
        };
        percent(g, tr("Opacité :"), &state_.opacity, "styleOpacity");
        connect(mode, &QComboBox::currentIndexChanged, this, [this, mode] {
            if (loading_) return;
            state_.blend = blendModeOf(mode);
            changed();
        });
        loaders_.push_back([this, mode] { selectBlendMode(mode, state_.blend); });
        QGridLayout* adv = group(v, tr("Fusion avancée"));
        percent(adv, tr("Opacité du fond :"), &state_.fill, "styleFill");
        // Couches : une couche décochée garde la valeur de dessous. Le mélange se fait en RVB : en CMJN et en Lab, ces
        // couches et Fusion si se règlent et s'enregistrent sans changer l'image (PhotoCraft) ; l'infobulle le dit
        const QStringList modeChannels = colorChannelNames(state_.mode);
        const bool oneChannel = modeChannels.size() == 1, limits = oneChannel || state_.mode == img::ColorMode::Rgb;
        const QString noEffect = tr("Sans effet dans le mode de ce document");
        auto* channels = new QHBoxLayout;
        int bit = 0;
        for (const QString& c : modeChannels) {
            auto* b = new QCheckBox(oneChannel ? c : state_.mode == img::ColorMode::Lab && bit == 0 ? QStringLiteral("L") : c.left(1));
            if (!limits) b->setToolTip(noEffect);
            b->setObjectName(QStringLiteral("styleChannel%1").arg(bit));
            const uint8_t mask = static_cast<uint8_t>(oneChannel ? 7 : 1 << bit);
            ++bit;
            connect(b, &QCheckBox::toggled, this, [this, mask, oneChannel](bool on) {
                if (loading_) return;
                state_.advanced.excluded = static_cast<uint8_t>(on ? state_.advanced.excluded & ~mask : state_.advanced.excluded | (oneChannel ? 1 : mask));
                changed();
            });
            loaders_.push_back([this, b, mask] {
                const QSignalBlocker block(b);
                b->setChecked(!(state_.advanced.excluded & mask));
            });
            channels->addWidget(b);
        }
        channels->addStretch();
        const int r0 = adv->rowCount();
        adv->addWidget(new QLabel(tr("Couches :")), r0, 0);
        adv->addLayout(channels, r0, 1, 1, 3);
        auto* knock = new QComboBox;
        knock->setObjectName(QStringLiteral("styleKnockout"));
        knock->addItems({tr("Sans"), tr("Faible"), tr("Fort")});
        connect(knock, &QComboBox::currentIndexChanged, this, [this](int i) {
            if (loading_) return;
            state_.advanced.knockout = static_cast<uint8_t>(std::clamp(i, 0, 2));
            changed();
        });
        loaders_.push_back([this, knock] {
            const QSignalBlocker block(knock);
            knock->setCurrentIndex(state_.advanced.knockout);
        });
        adv->addWidget(new QLabel(tr("Masquage :")), r0 + 1, 0);
        adv->addWidget(knock, r0 + 1, 1);
        int r = r0 + 2;
        // Options de groupe (règles de PhotoCraft)
        const std::pair<QString, bool img::AdvancedBlending::*> flags[] = {
            {tr("Fusionner les effets intérieurs en tant que groupe"), &img::AdvancedBlending::blendInterior},
            {tr("Fusionner les calques écrêtés en tant que groupe"), &img::AdvancedBlending::blendClipped},
            {tr("Les calques transparents définissent la forme"), &img::AdvancedBlending::transparencyShapes},
            {tr("Le masque de fusion masque les effets"), &img::AdvancedBlending::maskHidesEffects},
            {tr("Le masque vectoriel masque les effets"), &img::AdvancedBlending::vmaskHidesEffects}};
        int flag = 0;
        for (const auto& [t, member] : flags) {
            auto* b = new QCheckBox(t);
            b->setObjectName(QStringLiteral("styleAdvanced%1").arg(flag++));
            connect(b, &QCheckBox::toggled, this, [this, member](bool on) {
                if (loading_) return;
                state_.advanced.*member = on;
                changed();
            });
            loaders_.push_back([this, b, member] {
                const QSignalBlocker block(b);
                b->setChecked(state_.advanced.*member);
            });
            adv->addWidget(b, r++, 0, 1, 4);
        }
        // Fusion conditionnelle : une couche (donnée : sa plage), puis les curseurs de ce calque et du calque sous-jacent.
        // Une image Lab n'a pas de Gris ; celui d'une image en niveaux de gris est sa seule couche, la plage 1 (PhotoCraft),
        // sauf si la composite est déjà réglée (documents d'avant)
        QGridLayout* cond = group(v, tr("Fusion conditionnelle"));
        auto* gray = new QComboBox;
        gray->setObjectName(QStringLiteral("styleBlendIfChannel"));
        const auto& whole = state_.advanced.blendIf[0];
        if (oneChannel) gray->addItem(tr("Gris"), whole[0].full() && whole[1].full() ? 1 : 0);
        else if (state_.mode != img::ColorMode::Lab) gray->addItem(tr("Gris"), 0);
        if (!oneChannel)
            for (int c = 0; c < modeChannels.size(); ++c) gray->addItem(modeChannels[c], c + 1);
        cond->addWidget(new QLabel(tr("Fusion si :")), 0, 0);
        cond->addWidget(gray, 0, 1);
        BlendIfSlider* sliders[2] = {};
        for (int side = 0; side < 2; ++side) {
            const QString label = side == 0 ? tr("Ce calque :") : tr("Calque sous-jacent :");
            auto* sl = new BlendIfSlider(label, [this, gray, side](const img::BlendRange& range) {
                if (loading_) return;
                state_.advanced.blendIf[static_cast<size_t>(gray->currentData().toInt())][static_cast<size_t>(side)] = range;
                changed();
            });
            sl->setObjectName(side == 0 ? QStringLiteral("styleBlendIfThis") : QStringLiteral("styleBlendIfUnder"));
            sliders[side] = sl;
            if (!limits) sl->setToolTip(noEffect);
            const int row = cond->rowCount();
            cond->addWidget(new QLabel(label), row, 0, Qt::AlignTop);
            cond->addWidget(sl, row, 1, 1, 3);
        }
        const auto showChannel = [this, gray, sliders] {
            const int c = gray->currentData().toInt();
            // La rampe n'est colorée que pour les couches RVB
            const QColor colors[4] = {Qt::white, QColor(255, 0, 0), QColor(0, 255, 0), QColor(0, 0, 255)};
            const bool rgb = state_.mode == img::ColorMode::Rgb;
            for (int side = 0; side < 2; ++side) {
                sliders[side]->setColor(rgb ? colors[c] : QColor(Qt::white));
                sliders[side]->setRange(state_.advanced.blendIf[static_cast<size_t>(c)][static_cast<size_t>(side)]);
            }
        };
        connect(gray, &QComboBox::currentIndexChanged, this, showChannel);
        loaders_.push_back(showChannel);
        blendCurves(group(v, tr("Courbes de fusion")), modeChannels);
        v->addStretch();
        // Sur un écran bas, la page défile
        QWidget*& shown = pageOf_[kBlending];
        const QScreen* screen = parentWidget() ? parentWidget()->screen() : QGuiApplication::primaryScreen();
        if (const int room = screen ? screen->availableGeometry().height() - 90 : 0; room > 0 && shown->sizeHint().height() > room) {
            QWidget* content = shown;
            pages_->removeWidget(content);
            auto* scroll = new QScrollArea;
            scroll->setFrameShape(QFrame::NoFrame);
            scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            scroll->setWidgetResizable(true);
            scroll->setWidget(content);
            scroll->setMinimumSize(content->minimumSizeHint().width() + scroll->verticalScrollBar()->sizeHint().width(), std::max(room, 300));
            pages_->addWidget(scroll);
            shown = scroll;
        }
    }

    // --- Biseautage et estampage
    {
        QVBoxLayout* v = page(static_cast<int>(FxKind::BevelEmboss), kindName(FxKind::BevelEmboss));
        QGridLayout* g = group(v, tr("Structure"));
        combo(g, tr("Style :"), {tr("Biseau externe"), tr("Biseau interne"), tr("Estampage"), tr("Estampage oreiller"), tr("Estampage du contour")},
              [](const Effect& e) { return static_cast<int>(e.style); }, [](Effect& e, int i) { e.style = static_cast<img::BevelStyle>(i); }, "bevelStyle");
        combo(g, tr("Technique :"), {tr("Lisse"), tr("Ciselé dur"), tr("Ciselé doux")}, [](const Effect& e) { return static_cast<int>(e.technique); },
              [](Effect& e, int i) { e.technique = static_cast<img::BevelTechnique>(i); });
        slider(g, tr("Profondeur :"), 1, 1000, QStringLiteral("%"), [](Effect& e) -> float& { return e.depth; }, 0.01, "bevelDepth");
        {
            const int row = g->rowCount();
            auto* upB = new QRadioButton(tr("Haut"));
            auto* downB = new QRadioButton(tr("Bas"));
            auto* line = new QHBoxLayout;
            line->addWidget(upB);
            line->addWidget(downB);
            line->addStretch();
            g->addWidget(new QLabel(tr("Direction :")), row, 0);
            g->addLayout(line, row, 1, 1, 3);
            connect(upB, &QRadioButton::toggled, this, [edited](bool on) { edited([&](Effect& e) { e.up = on; }); });
            loaders_.push_back([this, upB, downB] {
                if (Effect* e = current()) (e->up ? upB : downB)->setChecked(true);
            });
        }
        slider(g, tr("Taille :"), 0, 250, tr("px"), [](Effect& e) -> float& { return e.size; }, 1, "bevelSize");
        slider(g, tr("Flou :"), 0, 16, tr("px"), [](Effect& e) -> float& { return e.soften; }, 1, "bevelSoften");
        QGridLayout* s = group(v, tr("Ombrage"));
        angleRow(s, true);
        slider(s, tr("Altitude :"), 0, 90, QStringLiteral("°"), [this](Effect& e) -> float& { return e.globalLight ? state_.light.altitude : e.altitude; }, 1, "bevelAltitude");
        contourRow(s, tr("Contour brillant :"), [](Effect& e) -> img::FxContour& { return e.gloss; }, [](Effect& e) -> bool& { return e.glossAntiAlias; });
        modeRow(s, tr("Mode tons clairs :"), [](Effect& e) -> img::BlendMode& { return e.blend; }, [](Effect& e) -> std::array<float, 3>& { return e.color; });
        slider(s, tr("Opacité :"), 0, 100, QStringLiteral("%"), [](Effect& e) -> float& { return e.opacity; }, 0.01, "bevelHighlight");
        modeRow(s, tr("Mode tons foncés :"), [](Effect& e) -> img::BlendMode& { return e.shadowBlend; },
                [](Effect& e) -> std::array<float, 3>& { return e.shadowColor; });
        slider(s, tr("Opacité :"), 0, 100, QStringLiteral("%"), [](Effect& e) -> float& { return e.shadowOpacity; }, 0.01, "bevelShadow");
        defaults(v);
    }
    {
        QVBoxLayout* v = page(kBevelContour, tr("Contour"));
        QGridLayout* g = group(v, tr("Éléments"));
        contourRow(g, tr("Contour :"), [](Effect& e) -> img::FxContour& { return e.bevelContourCurve; }, nullptr);
        slider(g, tr("Étendue :"), 1, 100, QStringLiteral("%"), [](Effect& e) -> float& { return e.bevelRange; }, 0.01, "bevelRange");
        v->addStretch();
    }
    {
        QVBoxLayout* v = page(kBevelTexture, tr("Texture"));
        QGridLayout* g = group(v, tr("Éléments"));
        patternRow(g);
        slider(g, tr("Échelle :"), 1, 1000, QStringLiteral("%"), [](Effect& e) -> float& { return e.patternScale; }, 0.01);
        slider(g, tr("Profondeur :"), -1000, 1000, QStringLiteral("%"), [](Effect& e) -> float& { return e.textureDepth; }, 0.01);
        auto* line = new QHBoxLayout;
        line->addWidget(check(tr("Inverser"), [](Effect& e) -> bool& { return e.textureInvert; }));
        line->addWidget(check(tr("Lier au calque"), [](Effect& e) -> bool& { return e.link; }));
        line->addStretch();
        g->addLayout(line, g->rowCount(), 0, 1, 4);
        v->addStretch();
    }

    // --- Contour
    {
        QVBoxLayout* v = page(static_cast<int>(FxKind::Stroke), kindName(FxKind::Stroke));
        QGridLayout* g = group(v, tr("Structure"));
        slider(g, tr("Taille :"), 1, 250, tr("px"), [](Effect& e) -> float& { return e.size; }, 1, "strokeSize");
        combo(g, tr("Position :"), {tr("Extérieur"), tr("Intérieur"), tr("Centre")}, [](const Effect& e) { return static_cast<int>(e.position); },
              [](Effect& e, int i) { e.position = static_cast<img::StrokePosition>(i); }, "strokePosition");
        modeRow(g, tr("Mode de fusion :"), [](Effect& e) -> img::BlendMode& { return e.blend; }, nullptr);
        slider(g, tr("Opacité :"), 0, 100, QStringLiteral("%"), [](Effect& e) -> float& { return e.opacity; }, 0.01);
        auto* over = new QCheckBox(tr("Surimpression"));
        over->setEnabled(false); // pas de séparation des couleurs
        g->addWidget(over, g->rowCount(), 0, 1, 4);
        QGridLayout* f = group(v, QString());
        auto* fillStack = new QStackedWidget;
        combo(f, tr("Type de remplissage :"), {tr("Couleur"), tr("Dégradé"), tr("Motif")},
              [fillStack](const Effect& e) {
                  fillStack->setCurrentIndex(static_cast<int>(e.fill));
                  return static_cast<int>(e.fill);
              },
              [fillStack](Effect& e, int i) {
                  e.fill = static_cast<img::FxFill>(i);
                  fillStack->setCurrentIndex(i);
              },
              "strokeFill");
        f->addWidget(fillStack, f->rowCount(), 0, 1, 4);
        auto* colorPage = new QWidget;
        auto* cg = new QGridLayout(colorPage);
        cg->addWidget(new QLabel(tr("Couleur :")), 0, 0);
        cg->addWidget(colorButton([](Effect& e) -> std::array<float, 3>& { return e.color; }, "strokeColor"), 0, 1, Qt::AlignLeft);
        fillStack->addWidget(colorPage);
        auto* gradPage = new QWidget;
        auto* gg = new QGridLayout(gradPage);
        gg->setColumnStretch(1, 1);
        gradientRow(gg);
        gg->addWidget(check(tr("Inverser"), [](Effect& e) -> bool& { return e.gradient.reverse; }), gg->rowCount() - 1, 2, 1, 2);
        combo(gg, tr("Style :"), gradientStyles + QStringList{tr("Forme éclatée")},
              [gradientType](const Effect& e) { return e.shapeBurst ? 5 : gradientType(e.gradient.style); },
              [types](Effect& e, int i) {
                  e.shapeBurst = i == 5;
                  if (i < 5) e.gradient.style = types[i];
              }, "strokeGradientStyle");
        gg->addWidget(check(tr("Aligner sur le calque"), [](Effect& e) -> bool& { return e.gradient.align; }), gg->rowCount() - 1, 2, 1, 2);
        slider(gg, tr("Angle :"), -180, 180, QStringLiteral("°"), [](Effect& e) -> float& { return e.gradient.angle; });
        slider(gg, tr("Échelle :"), 10, 150, QStringLiteral("%"), [](Effect& e) -> float& { return e.gradient.scale; }, 0.01);
        gradientMethod(gg, "strokeGradientMethod");
        gg->addWidget(check(tr("Simuler"), [](Effect& e) -> bool& { return e.gradient.dither; }, "strokeDither"), gg->rowCount() - 1, 2, 1, 2);
        fillStack->addWidget(gradPage);
        auto* patPage = new QWidget;
        auto* pg = new QGridLayout(patPage);
        pg->setColumnStretch(1, 1);
        patternRow(pg);
        slider(pg, tr("Échelle :"), 1, 1000, QStringLiteral("%"), [](Effect& e) -> float& { return e.patternScale; }, 0.01);
        pg->addWidget(check(tr("Lier au calque"), [](Effect& e) -> bool& { return e.link; }), pg->rowCount(), 0, 1, 4);
        fillStack->addWidget(patPage);
        defaults(v);
    }

    // --- Ombres (interne et portée)
    for (const FxKind k : {FxKind::InnerShadow, FxKind::DropShadow}) {
        const bool drop = k == FxKind::DropShadow;
        QVBoxLayout* v = page(static_cast<int>(k), kindName(k));
        QGridLayout* g = group(v, tr("Structure"));
        modeRow(g, tr("Mode de fusion :"), [](Effect& e) -> img::BlendMode& { return e.blend; }, [](Effect& e) -> std::array<float, 3>& { return e.color; });
        slider(g, tr("Opacité :"), 0, 100, QStringLiteral("%"), [](Effect& e) -> float& { return e.opacity; }, 0.01, drop ? "shadowOpacity" : nullptr);
        angleRow(g, true, true);
        // Piste de 0 à 300 px (PhotoCraft) ; au clavier, la distance va jusqu'à 30 000 px, comme dans les fichiers PSD
        slider(g, tr("Distance :"), 0, 300, tr("px"), [](Effect& e) -> float& { return e.distance; }, 1, drop ? "shadowDistance" : nullptr, 30000);
        slider(g, drop ? tr("Grossi :") : tr("Maigri :"), 0, 100, QStringLiteral("%"), [](Effect& e) -> float& { return e.spread; }, 0.01, drop ? "shadowSpread" : nullptr);
        slider(g, tr("Taille :"), 0, 250, tr("px"), [](Effect& e) -> float& { return e.size; }, 1, drop ? "shadowSize" : nullptr);
        QGridLayout* q = group(v, tr("Qualité"));
        contourRow(q, tr("Contour :"), [](Effect& e) -> img::FxContour& { return e.contour; }, [](Effect& e) -> bool& { return e.antiAlias; });
        slider(q, tr("Bruit :"), 0, 100, QStringLiteral("%"), [](Effect& e) -> float& { return e.noise; }, 0.01);
        if (drop) q->addWidget(check(tr("Le calque masque l'ombre portée"), [](Effect& e) -> bool& { return e.knocksOut; }, "knocksOut"), q->rowCount(), 0, 1, 4);
        defaults(v);
    }

    // --- Lueurs (interne et externe)
    for (const FxKind k : {FxKind::InnerGlow, FxKind::OuterGlow}) {
        const bool inner = k == FxKind::InnerGlow;
        QVBoxLayout* v = page(static_cast<int>(k), kindName(k));
        QGridLayout* g = group(v, tr("Structure"));
        modeRow(g, tr("Mode de fusion :"), [](Effect& e) -> img::BlendMode& { return e.blend; }, nullptr);
        slider(g, tr("Opacité :"), 0, 100, QStringLiteral("%"), [](Effect& e) -> float& { return e.opacity; }, 0.01);
        slider(g, tr("Bruit :"), 0, 100, QStringLiteral("%"), [](Effect& e) -> float& { return e.noise; }, 0.01);
        {
            const int row = g->rowCount();
            auto* plain = new QRadioButton;
            auto* grad = new QRadioButton;
            auto* line = new QHBoxLayout;
            line->addWidget(plain);
            line->addWidget(colorButton([](Effect& e) -> std::array<float, 3>& { return e.color; }));
            line->addSpacing(12);
            line->addWidget(grad);
            QToolButton* gc = gradientRow(nullptr); // sans l'étiquette « Dégradé : », qui restait orpheline
            line->addWidget(gc);
            line->addStretch();
            g->addLayout(line, row, 0, 1, 4);
            connect(grad, &QRadioButton::toggled, this, [edited](bool on) { edited([&](Effect& e) { e.fill = on ? img::FxFill::Gradient : img::FxFill::Color; }); });
            loaders_.push_back([this, plain, grad] {
                if (Effect* e = current()) (e->fill == img::FxFill::Gradient ? grad : plain)->setChecked(true);
            });
        }
        QGridLayout* el = group(v, tr("Éléments"));
        combo(el, tr("Technique :"), {tr("Plus flou"), tr("Précise")}, [](const Effect& e) { return e.precise ? 1 : 0; },
              [](Effect& e, int i) { e.precise = i == 1; });
        if (inner) {
            const int row = el->rowCount();
            auto* center = new QRadioButton(tr("Centre"));
            auto* edge = new QRadioButton(tr("Contour"));
            auto* line = new QHBoxLayout;
            line->addWidget(center);
            line->addWidget(edge);
            line->addStretch();
            el->addWidget(new QLabel(tr("Source :")), row, 0);
            el->addLayout(line, row, 1, 1, 3);
            connect(center, &QRadioButton::toggled, this, [edited](bool on) { edited([&](Effect& e) { e.center = on; }); });
            loaders_.push_back([this, center, edge] {
                if (Effect* e = current()) (e->center ? center : edge)->setChecked(true);
            });
        }
        slider(el, inner ? tr("Maigri :") : tr("Grossi :"), 0, 100, QStringLiteral("%"), [](Effect& e) -> float& { return e.spread; }, 0.01, inner ? nullptr : "glowSpread");
        slider(el, tr("Taille :"), 0, 250, tr("px"), [](Effect& e) -> float& { return e.size; }, 1, inner ? nullptr : "glowSize");
        QGridLayout* q = group(v, tr("Qualité"));
        contourRow(q, tr("Contour :"), [](Effect& e) -> img::FxContour& { return e.contour; }, [](Effect& e) -> bool& { return e.antiAlias; });
        slider(q, tr("Étendue :"), 1, 100, QStringLiteral("%"), [](Effect& e) -> float& { return e.range; }, 0.01);
        slider(q, tr("Variation :"), 0, 100, QStringLiteral("%"), [](Effect& e) -> float& { return e.jitter; }, 0.01, inner ? "innerGlowJitter" : "glowJitter");
        defaults(v);
    }

    // --- Satin
    {
        QVBoxLayout* v = page(static_cast<int>(FxKind::Satin), kindName(FxKind::Satin));
        QGridLayout* g = group(v, tr("Structure"));
        modeRow(g, tr("Mode de fusion :"), [](Effect& e) -> img::BlendMode& { return e.blend; }, [](Effect& e) -> std::array<float, 3>& { return e.color; });
        slider(g, tr("Opacité :"), 0, 100, QStringLiteral("%"), [](Effect& e) -> float& { return e.opacity; }, 0.01);
        angleRow(g, false);
        slider(g, tr("Distance :"), 1, 250, tr("px"), [](Effect& e) -> float& { return e.distance; });
        slider(g, tr("Taille :"), 0, 250, tr("px"), [](Effect& e) -> float& { return e.size; });
        contourRow(g, tr("Contour :"), [](Effect& e) -> img::FxContour& { return e.contour; }, [](Effect& e) -> bool& { return e.antiAlias; });
        g->addWidget(check(tr("Inverser"), [](Effect& e) -> bool& { return e.invert; }), g->rowCount(), 0, 1, 4);
        defaults(v);
    }

    // --- Incrustations
    {
        QVBoxLayout* v = page(static_cast<int>(FxKind::ColorOverlay), kindName(FxKind::ColorOverlay));
        QGridLayout* g = group(v, tr("Couleur"));
        modeRow(g, tr("Mode de fusion :"), [](Effect& e) -> img::BlendMode& { return e.blend; }, [](Effect& e) -> std::array<float, 3>& { return e.color; });
        slider(g, tr("Opacité :"), 0, 100, QStringLiteral("%"), [](Effect& e) -> float& { return e.opacity; }, 0.01, "overlayOpacity");
        defaults(v);
    }
    {
        QVBoxLayout* v = page(static_cast<int>(FxKind::GradientOverlay), kindName(FxKind::GradientOverlay));
        QGridLayout* g = group(v, tr("Dégradé"));
        modeRow(g, tr("Mode de fusion :"), [](Effect& e) -> img::BlendMode& { return e.blend; }, nullptr);
        g->addWidget(check(tr("Simuler"), [](Effect& e) -> bool& { return e.gradient.dither; }), g->rowCount() - 1, 2, 1, 2);
        slider(g, tr("Opacité :"), 0, 100, QStringLiteral("%"), [](Effect& e) -> float& { return e.opacity; }, 0.01);
        gradientRow(g, true);
        g->addWidget(check(tr("Inverser"), [](Effect& e) -> bool& { return e.gradient.reverse; }), g->rowCount() - 1, 2, 1, 2);
        combo(g, tr("Style :"), gradientStyles, [gradientType](const Effect& e) { return gradientType(e.gradient.style); },
              [types](Effect& e, int i) { e.gradient.style = types[i]; });
        g->addWidget(check(tr("Aligner sur le calque"), [](Effect& e) -> bool& { return e.gradient.align; }), g->rowCount() - 1, 2, 1, 2);
        slider(g, tr("Angle :"), -180, 180, QStringLiteral("°"), [](Effect& e) -> float& { return e.gradient.angle; });
        // Le dégradé revient au centre du calque, le reste ne change pas (PhotoCraft #14904)
        auto* align = new QPushButton(tr("Réinitialiser l'alignement"));
        align->setObjectName(QStringLiteral("overlayResetAlignment"));
        align->setAutoDefault(false);
        connect(align, &QPushButton::clicked, this, [this] {
            Effect* e = current();
            if (!e || (e->gradient.offsetX == 0 && e->gradient.offsetY == 0)) return;
            e->gradient.offsetX = e->gradient.offsetY = 0;
            changed();
        });
        g->addWidget(align, g->rowCount(), 1, 1, 2, Qt::AlignLeft);
        slider(g, tr("Échelle :"), 10, 150, QStringLiteral("%"), [](Effect& e) -> float& { return e.gradient.scale; }, 0.01);
        gradientMethod(g, "effectGradientMethod");
        defaults(v);
    }
    {
        QVBoxLayout* v = page(static_cast<int>(FxKind::PatternOverlay), kindName(FxKind::PatternOverlay));
        QGridLayout* g = group(v, tr("Motif"));
        modeRow(g, tr("Mode de fusion :"), [](Effect& e) -> img::BlendMode& { return e.blend; }, nullptr);
        slider(g, tr("Opacité :"), 0, 100, QStringLiteral("%"), [](Effect& e) -> float& { return e.opacity; }, 0.01);
        patternRow(g, true);
        slider(g, tr("Angle :"), -180, 180, QStringLiteral("°"), [](Effect& e) -> float& { return e.patternAngle; }, 1, "overlayAngle");
        slider(g, tr("Échelle :"), 1, 1000, QStringLiteral("%"), [](Effect& e) -> float& { return e.patternScale; }, 0.01);
        auto* link = new QCheckBox(tr("Lier au calque"));
        link->setObjectName(QStringLiteral("overlayLink"));
        connect(link, &QCheckBox::toggled, this, [this, edited](bool on) { edited([&](Effect& e) { setLink(e, on); }); });
        loaders_.push_back([this, link] {
            if (Effect* e = current()) link->setChecked(e->link);
        });
        g->addWidget(link, g->rowCount(), 0, 1, 4);
        defaults(v);
    }
}

std::optional<img::GlobalLight> askGlobalLight(QWidget* parent, img::GlobalLight start, const std::function<void(img::GlobalLight)>& preview)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("Éclairage global"));
    auto* root = new QHBoxLayout(&dlg);
    auto* box = new QGroupBox(QObject::tr("Éclairage global"));
    auto* g = new QGridLayout(box);
    auto* dial = new AngleDial;
    dial->setFixedSize(64, 64);
    auto* angle = new QDoubleSpinBox;
    angle->setRange(-180, 180);
    angle->setDecimals(0);
    angle->setSuffix(QStringLiteral(" °"));
    angle->setValue(start.angle);
    angle->setObjectName(QStringLiteral("lightAngle"));
    dial->setAngle(start.angle);
    auto* altitude = new QDoubleSpinBox;
    altitude->setRange(0, 90);
    altitude->setDecimals(0);
    altitude->setSuffix(QStringLiteral(" °"));
    altitude->setValue(start.altitude);
    g->addWidget(dial, 0, 0, 2, 1);
    g->addWidget(new QLabel(QObject::tr("Angle :")), 0, 1);
    g->addWidget(angle, 0, 2);
    g->addWidget(new QLabel(QObject::tr("Altitude :")), 1, 1);
    g->addWidget(altitude, 1, 2);
    root->addWidget(box);
    auto* buttons = new QVBoxLayout;
    auto* ok = new QPushButton(QObject::tr("OK"));
    ok->setDefault(true);
    auto* cancel = new QPushButton(QObject::tr("Annuler"));
    auto* show = new QCheckBox(QObject::tr("Aperçu"));
    // Gardé jusqu'à la fermeture d'Imagine, même après Annuler ; coché à nouveau au prochain lancement (PhotoCraft #14674, #14994)
    static bool previewed = true;
    show->setObjectName(QStringLiteral("lightPreview"));
    show->setChecked(previewed);
    QObject::connect(show, &QCheckBox::toggled, &dlg, [](bool on) { previewed = on; });
    buttons->addWidget(ok);
    buttons->addWidget(cancel);
    buttons->addWidget(show);
    show->setVisible(bool(preview)); // sans document, rien à prévisualiser (PhotoCraft 6483b470ab)
    buttons->addStretch();
    root->addLayout(buttons);
    QObject::connect(ok, &QPushButton::clicked, &dlg, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    const auto read = [&] { return img::GlobalLight{static_cast<float>(angle->value()), static_cast<float>(altitude->value())}; };
    const auto update = [&] {
        if (preview) preview(show->isChecked() ? read() : start);
    };
    QObject::connect(dial, &AngleDial::moved, angle, &QDoubleSpinBox::setValue);
    QObject::connect(angle, &QDoubleSpinBox::valueChanged, &dlg, [&](double v) {
        dial->setAngle(v);
        update();
    });
    QObject::connect(altitude, &QDoubleSpinBox::valueChanged, &dlg, update);
    QObject::connect(show, &QCheckBox::toggled, &dlg, update);
    const bool accepted = dlg.exec() == QDialog::Accepted;
    if (preview) preview(start);
    if (!accepted) return std::nullopt;
    return read();
}

std::optional<double> askScaleEffects(QWidget* parent, const std::function<void(double)>& preview)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("Mise à l'échelle des effets de calque"));
    auto* root = new QHBoxLayout(&dlg);
    auto* left = new QVBoxLayout;
    auto* line = new QHBoxLayout;
    auto* field = new QDoubleSpinBox;
    field->setRange(1, 1000);
    field->setDecimals(0);
    field->setSuffix(QStringLiteral(" %"));
    field->setValue(100);
    field->setObjectName(QStringLiteral("effectsScale"));
    line->addWidget(new QLabel(QObject::tr("Échelle :")));
    line->addWidget(field);
    left->addLayout(line);
    auto* slider = new QSlider(Qt::Horizontal);
    slider->setRange(1, 1000);
    slider->setValue(100);
    left->addWidget(slider);
    root->addLayout(left);
    auto* buttons = new QVBoxLayout;
    auto* ok = new QPushButton(QObject::tr("OK"));
    ok->setDefault(true);
    auto* cancel = new QPushButton(QObject::tr("Annuler"));
    auto* show = new QCheckBox(QObject::tr("Aperçu"));
    // Gardé jusqu'à la fermeture d'Imagine, même après Annuler ; coché à nouveau au prochain lancement (PhotoCraft #14674, #14994)
    static bool previewed = true;
    show->setObjectName(QStringLiteral("effectsScalePreview"));
    show->setProperty("actionSkip", true); // l'aperçu n'est pas un réglage de l'étape
    show->setChecked(previewed);
    QObject::connect(show, &QCheckBox::toggled, &dlg, [](bool on) { previewed = on; });
    buttons->addWidget(ok);
    buttons->addWidget(cancel);
    buttons->addWidget(show);
    root->addLayout(buttons);
    QObject::connect(ok, &QPushButton::clicked, &dlg, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    QObject::connect(slider, &QSlider::valueChanged, field, [field](int v) { field->setValue(v); });
    const auto update = [&] { preview(show->isChecked() ? field->value() : 100.0); };
    QObject::connect(field, &QDoubleSpinBox::valueChanged, &dlg, [&](double v) {
        const QSignalBlocker b(slider);
        slider->setValue(static_cast<int>(v));
        update();
    });
    QObject::connect(show, &QCheckBox::toggled, &dlg, update);
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return field->value();
}
