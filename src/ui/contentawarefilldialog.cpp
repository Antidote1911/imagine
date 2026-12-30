#include "contentawarefilldialog.h"

#include "colorpicker.h"
#include "icons.h"
#include "screenzoom.h"

#include "core/colormanage.h"
#include "core/geometry.h"
#include "undokeys.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <functional>

namespace {

ContentAwareFillDialog* gCurrent = nullptr;

using Tool = ContentAwareFillDialog::Tool;
using LassoMode = ContentAwareFillDialog::LassoMode;
using Output = ContentAwareFillDialog::Output;
using Op = img::CafFillEdit::Op;

constexpr int kProxySide = 1600;    // plus grand côté de l'image réduite de la vue
constexpr int kPreviewSide = 4096;  // au-delà, l'aperçu rempli a aussi une image réduite, pour la vue d'ensemble
constexpr double kFreehandStep = 0.5;

struct ToolDef {
    Tool tool;
    const char* name;
    const char* icon;
    const char* command; // sa touche (taskspacekeys.h)
    const char* object;
};
const ToolDef kTools[] = {
    {Tool::Brush, QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Outil Brosse d'échantillonnage"), "brush", "fill.sampling_brush", "cafBrush"},
    {Tool::Lasso, QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Outil Lasso"), "lasso", "fill.lasso", "cafLasso"},
    {Tool::Hand, QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Outil Main"), "hand", "fill.hand", "cafHand"},
    {Tool::Zoom, QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Outil Zoom"), "zoom-in", "fill.zoom", "cafZoom"},
};

const char* const kSamplingNames[] = {QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Automatique"), QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Rectangulaire"),
                                      QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Personnalisée")};
const char* const kSamplingIds[] = {"auto", "rectangular", "custom"};
const char* const kColorNames[] = {QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Aucune"), QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Par défaut"),
                                   QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Elevée"), QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Très élevée")};
const char* const kRotationNames[] = {QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Aucune"), QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Faible"),
                                      QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Moyenne"), QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Elevée"),
                                      QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Totale")};
const char* const kOutputNames[] = {QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Calque actif"), QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Nouveau calque"),
                                    QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Dupliquer le calque")};
const char* const kOutputIds[] = {"current", "new", "duplicate"};
const char* const kCustomHint = QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Peignez avec la Brosse d'échantillonnage pour ajouter une zone d'échantillonnage.");

size_t pointsIn(const ContentAwareFillDialog::State& s)
{
    size_t n = 0;
    for (const auto& t : s.strokes) n += t.points.size();
    for (const auto& e : s.edits) n += e.points.size();
    return n;
}

bool addsSomething(const std::vector<img::SamplingStroke>& strokes)
{
    return std::any_of(strokes.begin(), strokes.end(), [](const img::SamplingStroke& s) { return s.add && !s.points.empty(); });
}

} // namespace

// --- Vue : l'image avec la zone d'échantillonnage (l'espace), ou l'aperçu rempli (le panneau Aperçu) ---

class CafView : public QWidget {
public:
    CafView(ContentAwareFillDialog* dlg, bool preview) : dlg_(dlg), preview_(preview)
    {
        setObjectName(preview ? QStringLiteral("cafPreviewView") : QStringLiteral("cafView"));
        setMouseTracking(true);
        setFocusPolicy(preview ? Qt::ClickFocus : Qt::StrongFocus);
        setMinimumSize(preview ? QSize(260, 200) : QSize(480, 360));
        setAttribute(Qt::WA_OpaquePaintEvent);
    }

    QPointF toView(QPointF doc) const { return origin_ + doc * scale_; }
    QPointF toDoc(QPointF v) const { return (v - origin_) / scale_; }
    // L'espace : toute l'image ; l'aperçu : la fenêtre d'échantillonnage
    void fit()
    {
        QRectF r(0, 0, dlg_->documentWidth(), dlg_->documentHeight());
        if (preview_ && !dlg_->window().empty()) {
            const img::Rect w = dlg_->window();
            r = QRectF(w.x, w.y, w.w, w.h);
        }
        if (r.isEmpty() || width() < 10) return;
        scale_ = bounded(std::min({(width() - 20) / r.width(), (height() - 20) / r.height(), screenzoom::scale(preview_ ? 32 : 1, *this)}));
        origin_ = QPointF(width() / 2.0, height() / 2.0) - r.center() * scale_;
        fitted_ = true;
        changed();
    }
    double bounded(double scale) const { return screenzoom::scale(std::clamp(screenzoom::shown(scale, *this), preview_ ? 0.1 : 0.01, 32.0), *this); }
    void setZoom(double shown)
    {
        const QPointF c(width() / 2.0, height() / 2.0);
        const QPointF doc = toDoc(c);
        scale_ = bounded(screenzoom::scale(shown, *this));
        origin_ = c - doc * scale_;
        fitted_ = false;
        changed();
    }
    void zoomAt(QPointF at, double factor)
    {
        const QPointF doc = toDoc(at);
        scale_ = bounded(scale_ * factor);
        origin_ = at - doc * scale_;
        fitted_ = false;
        changed();
    }
    void setSpace(bool down)
    {
        space_ = down;
        updateCursor();
    }
    void updateCursor()
    {
        const Tool t = preview_ ? Tool::Hand : dlg_->tool();
        if (space_ || t == Tool::Hand) setCursor(panning_ ? Qt::ClosedHandCursor : Qt::OpenHandCursor);
        else if (t == Tool::Brush) setCursor(Qt::BlankCursor);
        else setCursor(Qt::CrossCursor);
        update();
    }
    std::function<void(double)> onZoom;

protected:
    void changed()
    {
        if (onZoom) onZoom(screenzoom::shown(scale_, *this) * 100);
        update();
    }
    // Un écran d'une autre densité change le pourcentage montré
    bool event(QEvent* e) override
    {
        if (e->type() == QEvent::DevicePixelRatioChange) fitted_ ? fit() : changed();
        return QWidget::event(e);
    }
    void resizeEvent(QResizeEvent*) override
    {
        if (fitted_ || first_) {
            first_ = false;
            fit();
        }
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor(40, 40, 40));
        const QRectF target(origin_, QSizeF(dlg_->documentWidth(), dlg_->documentHeight()) * scale_);
        p.save();
        p.setClipRect(target);
        {
            const int c = 8;
            p.fillRect(target, Qt::white);
            for (int y = static_cast<int>(target.top()); y < target.bottom(); y += c)
                for (int x = static_cast<int>(target.left()) + (((y - static_cast<int>(target.top())) / c) % 2) * c; x < target.right(); x += 2 * c)
                    p.fillRect(x, y, c, c, QColor(204, 204, 204));
        }
        const int k = dlg_->reduction();
        p.setRenderHint(QPainter::SmoothPixmapTransform, screenzoom::shown(scale_, *this) * k < 2);
        const QImage& img = dlg_->image();
        if (!img.isNull()) p.drawImage(QRectF(origin_, QSizeF(img.width() * k, img.height() * k) * scale_), img);
        if (preview_) {
            if (dlg_->previewReady()) {
                const img::Rect r = dlg_->previewRect();
                // Les pixels mêmes qu'Appliquer écrit, sauf quand l'image réduite en montre déjà assez (PhotoCraft #6530)
                const QImage &full = dlg_->previewImage(), &small = dlg_->smallPreview();
                const QImage& im = !small.isNull() && scale_ * devicePixelRatioF() * r.w <= small.width() ? small : full;
                const QRectF whole(toView(QPointF(r.x, r.y)), QSizeF(r.w, r.h) * scale_);
                const double kx = im.width() / whole.width(), ky = im.height() / whole.height();
                // La seule partie visible, par pixels entiers
                const QRectF seen = whole & QRectF(rect());
                const QRect from = QRectF((seen.x() - whole.x()) * kx, (seen.y() - whole.y()) * ky, seen.width() * kx, seen.height() * ky)
                                       .toAlignedRect().adjusted(-1, -1, 1, 1) & im.rect();
                if (!seen.isEmpty()) p.drawImage(QRectF(whole.x() + from.x() / kx, whole.y() + from.y() / ky, from.width() / kx, from.height() / ky), im, from);
            }
            p.restore();
            return;
        }
        if (dlg_->showOverlay() && !dlg_->tintHidden() && !dlg_->tint().isNull())
            p.drawImage(QRectF(origin_, QSizeF(dlg_->tint().width() * k, dlg_->tint().height() * k) * scale_), dlg_->tint());
        p.restore();
        paintGesture(p);
        if (dlg_->tool() == Tool::Brush && underMouse() && !space_ && !panning_) {
            const double r = dlg_->brushSize() / 2 * scale_;
            const QPointF c = resizing_ ? resizeAt_ : mouse_;
            p.setRenderHint(QPainter::Antialiasing);
            for (const auto& [color, width] : {std::pair{QColor(0, 0, 0, 160), 3.0}, std::pair{QColor(255, 255, 255, 230), 1.0}}) {
                p.setPen(QPen(color, width));
                p.setBrush(Qt::NoBrush);
                p.drawEllipse(c, r, r);
                if (!resizing_) {
                    const bool add = dlg_->brushAdd() != bool(QApplication::keyboardModifiers() & Qt::AltModifier);
                    const QPointF b = c + QPointF(r * 0.72 + 6, r * 0.72 + 6);
                    p.drawLine(b - QPointF(4, 0), b + QPointF(4, 0));
                    if (add) p.drawLine(b - QPointF(0, 4), b + QPointF(0, 4));
                }
            }
        }
    }
    void paintGesture(QPainter& p)
    {
        p.save();
        const auto antsLine = [&](const QPolygonF& line) {
            for (const QPen& pen : {QPen(Qt::black, 1), QPen(Qt::white, 1, Qt::DashLine)}) {
                p.setPen(pen);
                p.setBrush(Qt::NoBrush);
                p.drawPolyline(line);
            }
        };
        // La zone de remplissage en pointillés
        const int k = dlg_->reduction();
        p.setRenderHint(QPainter::Antialiasing, false);
        for (const QPen& pen : {QPen(Qt::black, 1), QPen(Qt::white, 1, Qt::DashLine)}) {
            p.setPen(pen);
            for (const img::Edge& e : ants_) p.drawLine(toView(QPointF(e.x0 * k, e.y0 * k)), toView(QPointF(e.x1 * k, e.y1 * k)));
        }
        p.setRenderHint(QPainter::Antialiasing);
        if (const auto& g = dlg_->gesture(); g && g->tool == Tool::Lasso) {
            QPolygonF line;
            for (const QPointF& pt : g->points) line << toView(pt);
            antsLine(line);
        }
        p.restore();
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        mouse_ = e->position();
        const Tool t = preview_ ? Tool::Hand : dlg_->tool();
        const Qt::KeyboardModifiers m = e->modifiers();
        // Redimensionner la brosse : Alt + glisser du bouton droit, ou Ctrl + Alt + glisser
        if (t == Tool::Brush && ((e->button() == Qt::RightButton && (m & Qt::AltModifier)) ||
                                 (e->button() == Qt::LeftButton && (m & Qt::AltModifier) && (m & Qt::ControlModifier)))) {
            resizing_ = true;
            resizeAt_ = e->position();
            resizeSize_ = dlg_->brushSize();
            update();
            return;
        }
        if (e->button() != Qt::LeftButton) return;
        if (space_ || t == Tool::Hand) {
            panning_ = true;
            panFrom_ = e->position();
            updateCursor();
            return;
        }
        if (t == Tool::Zoom) {
            zoomAt(e->position(), (m & Qt::AltModifier) ? 0.5 : 2.0);
            return;
        }
        dlg_->press(toDoc(e->position()), m);
        update();
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        mouse_ = e->position();
        if (resizing_) {
            dlg_->setBrushSize(std::clamp(resizeSize_ + 2 * (e->position().x() - resizeAt_.x()) / scale_, 1.0, 5000.0));
            update();
            return;
        }
        if (panning_) {
            origin_ += e->position() - panFrom_;
            panFrom_ = e->position();
            fitted_ = false;
            update();
            return;
        }
        if (!preview_) dlg_->move(toDoc(e->position()));
        update();
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (resizing_) {
            resizing_ = false;
            update();
            return;
        }
        if (e->button() != Qt::LeftButton) return;
        if (panning_) {
            panning_ = false;
            updateCursor();
            return;
        }
        if (!preview_) dlg_->release(toDoc(e->position()));
        update();
    }
    void wheelEvent(QWheelEvent* e) override
    {
        if (preview_ || (e->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) {
            zoomAt(e->position(), e->angleDelta().y() > 0 ? 1.25 : 0.8);
        } else {
            origin_ += QPointF(e->angleDelta().x(), e->angleDelta().y()) / 2;
            fitted_ = false;
            update();
        }
    }
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }

public:
    std::vector<img::Edge> ants_;

private:
    ContentAwareFillDialog* dlg_;
    bool preview_;
    double scale_ = 1;
    QPointF origin_;
    bool fitted_ = true, first_ = true, space_ = false, panning_ = false, resizing_ = false;
    QPointF panFrom_, mouse_, resizeAt_;
    double resizeSize_ = 20;
};

// --- Espace de travail ---

QString ContentAwareFillDialog::tr(const char* text) { return QCoreApplication::translate("ContentAwareFillDialog", text); }

ContentAwareFillDialog* currentContentAwareFillDialog() { return gCurrent; }

struct ContentAwareFillDialog::PreviewResult {
    bool cancelled = false, unfilled = false;
    QString error;
    QImage image, small;
    img::Rect rect;
};

ContentAwareFillDialog::ContentAwareFillDialog(QWidget* parent, Session* session) : QDialog(parent), session_(session)
{
    gCurrent = this;
    setObjectName(QStringLiteral("contentAwareFillDialog"));
    new UndoKeys(this, [this](bool back) { // par keyPressEvent, où une touche donnée à l'espace passe avant
        QKeyEvent key(QEvent::KeyPress, Qt::Key_Z, back ? Qt::KeyboardModifiers(Qt::ControlModifier) : Qt::ControlModifier | Qt::ShiftModifier);
        keyPressEvent(&key);
    });
    const img::Document& doc = session->doc();
    w_ = doc.width();
    h_ = doc.height();
    canvas_ = doc.bounds();
    layer_ = doc.active();
    layerName_ = QString::fromStdString(doc.layer(layer_).name);
    k_ = std::max(1, (std::max(w_, h_) + kProxySide - 1) / kProxySide);
    pw_ = (w_ + k_ - 1) / k_;
    ph_ = (h_ + k_ - 1) / k_;
    loadSettings();
    history_ = {state_};
    pos_ = 0;
    refreshImage();
    std::string why;
    if (!replan(&why)) {
        // Une option mémorisée qui ne s'applique pas ici (Personnalisée sans trait n'en est pas une) : Automatique
        state_.sampling = img::CafSampling::Auto;
        history_ = {state_};
        replan();
    }
    // La brosse prend le dixième de la fenêtre d'échantillonnage, comme dans PhotoCraft
    img::Rect hb;
    for (int y = 0; y < ph_; ++y)
        for (int x = 0; x < pw_; ++x)
            if (holePx_[static_cast<size_t>(y) * pw_ + x]) hb = hb.united({x * k_, y * k_, k_, k_});
    brush_ = std::clamp(img::defaultSamplingBrush(hb), 1.0, 5000.0);
    buildUi();
    syncControls();
    updateTitle(100);
    resize(1400, 860);
    schedulePreview();
}

ContentAwareFillDialog::~ContentAwareFillDialog()
{
    stopPreview();
    gCurrent = nullptr;
}

void ContentAwareFillDialog::updateTitle(double zoomPercent)
{
    setWindowTitle(tr("Remplissage d'après le contenu (%1, %2 %)").arg(layerName_, QLocale().toString(zoomPercent, 'f', zoomPercent < 10 ? 1 : 0)));
}

// Une version d'avant ne gardait que les réglages de l'espace de travail : ils sont repris une fois (PhotoCraft,
// carry_forward_shared). Ensuite, seul un remplissage fait change les réglages retenus.
static void carryMemoryForward(QSettings& st)
{
    if (st.contains(QStringLiteral("filled/known"))) return;
    for (const char* key : {"sampling", "sampleAllLayers", "output"})
        if (st.contains(QLatin1String(key))) st.setValue(QStringLiteral("filled/") + QLatin1String(key), st.value(QLatin1String(key)));
    st.setValue(QStringLiteral("filled/known"), true);
}

ContentFillMemory rememberedContentFill()
{
    QSettings st;
    st.beginGroup(QStringLiteral("contentAwareFill"));
    carryMemoryForward(st);
    st.beginGroup(QStringLiteral("filled"));
    ContentFillMemory m;
    const QString s = st.value(QStringLiteral("sampling")).toString(), o = st.value(QStringLiteral("output")).toString();
    for (int i = 0; i < 3; ++i) {
        if (s == QLatin1String(kSamplingIds[i])) m.request.sampling = static_cast<img::CafSampling>(i);
        if (o == QLatin1String(kOutputIds[i])) m.output = static_cast<Output>(i);
    }
    if (st.contains(QStringLiteral("sampleAllLayers"))) m.sampleAll = st.value(QStringLiteral("sampleAllLayers")).toBool();
    m.request.color = static_cast<img::ColorAdaptation>(std::clamp(st.value(QStringLiteral("color"), int(img::ColorAdaptation::Default)).toInt(), 0, 3));
    m.request.rotation = static_cast<img::RotationAdaptation>(std::clamp(st.value(QStringLiteral("rotation"), 0).toInt(), 0, 4));
    m.request.scale = st.value(QStringLiteral("scale"), false).toBool();
    m.request.mirror = st.value(QStringLiteral("mirror"), false).toBool();
    return m;
}

const char* const kCustomAreaNotRemembered = QT_TRANSLATE_NOOP(
    "ContentAwareFillDialog", "Cette étape se joue avec les réglages retenus du Remplissage d'après le contenu, mais leur zone d'échantillonnage Personnalisée n'est pas retenue. "
                              "Faites un remplissage avec une zone Automatique ou Rectangulaire dans Remplissage d'après le contenu, puis rejouez l'étape.");

QStringList contentFillDetails(const img::atn::Op& op)
{
    const auto rq = img::atn::contentFill(op);
    if (!rq) return {};
    const auto tr = [](const char* text) { return ContentAwareFillDialog::tr(text); };
    QStringList out{tr(kSamplingNames[static_cast<size_t>(rq->sampling)]), tr(kColorNames[static_cast<size_t>(rq->color)]), tr(kRotationNames[static_cast<size_t>(rq->rotation)])};
    if (op.v[1] != 0) out << tr("Échantillonner tous les calques");
    if (rq->scale) out << tr("Mise à l'échelle");
    if (rq->mirror) out << tr("Miroir");
    return out << tr(kOutputNames[static_cast<size_t>(op.v[5])]);
}

void ContentAwareFillDialog::setSettings(const img::CafRequest& request, bool sampleAll, Output output)
{
    state_ = {request.sampling, request.strokes, request.edits};
    color_ = request.color;
    rotation_ = request.rotation;
    scale_ = request.scale;
    mirror_ = request.mirror;
    sampleAll_ = sampleAll;
    output_ = output;
    settle();
    replan();
    syncControls();
    schedulePreview();
}

void ContentAwareFillDialog::loadSettings()
{
    // Tout est mémorisé sauf les Paramètres de remplissage, qui rouvrent à leurs valeurs par défaut (PhotoCraft)
    QSettings st;
    st.beginGroup(QStringLiteral("contentAwareFill"));
    carryMemoryForward(st);
    const QString s = st.value(QStringLiteral("sampling"), QStringLiteral("auto")).toString();
    for (int i = 0; i < 3; ++i)
        if (s == QLatin1String(kSamplingIds[i])) state_.sampling = static_cast<img::CafSampling>(i);
    sampleAll_ = st.value(QStringLiteral("sampleAllLayers"), false).toBool();
    showOverlay_ = st.value(QStringLiteral("showOverlay"), true).toBool();
    opacity_ = std::clamp(st.value(QStringLiteral("opacity"), 50).toInt(), 0, 100);
    const QColor c(st.value(QStringLiteral("color"), QStringLiteral("#85d044")).toString());
    if (c.isValid()) overlayColor_ = c;
    indicatesExcluded_ = st.value(QStringLiteral("indicatesExcluded"), false).toBool();
    const QString o = st.value(QStringLiteral("output"), QStringLiteral("new")).toString();
    for (int i = 0; i < 3; ++i)
        if (o == QLatin1String(kOutputIds[i])) output_ = static_cast<Output>(i);
}

void ContentAwareFillDialog::saveSettings() const
{
    QSettings st;
    st.beginGroup(QStringLiteral("contentAwareFill"));
    st.setValue(QStringLiteral("sampling"), QString::fromLatin1(kSamplingIds[static_cast<int>(state_.sampling)]));
    st.setValue(QStringLiteral("sampleAllLayers"), sampleAll_);
    st.setValue(QStringLiteral("showOverlay"), showOverlay_);
    st.setValue(QStringLiteral("opacity"), opacity_);
    st.setValue(QStringLiteral("color"), overlayColor_.name());
    st.setValue(QStringLiteral("indicatesExcluded"), indicatesExcluded_);
    st.setValue(QStringLiteral("output"), QString::fromLatin1(kOutputIds[static_cast<int>(output_)]));
}

void ContentAwareFillDialog::buildUi()
{
    // Barre d'options : celle de la Brosse d'échantillonnage, ou celle du Lasso
    auto* bar = new QHBoxLayout;
    bar->setSpacing(6);
    brushBar_ = new QWidget;
    {
        auto* l = new QHBoxLayout(brushBar_);
        l->setContentsMargins(0, 0, 0, 0);
        addButton_ = new QToolButton;
        addButton_->setObjectName(QStringLiteral("cafBrushAdd"));
        addButton_->setIcon(icons::get(QStringLiteral("plus")));
        addButton_->setToolTip(tr("Ajouter à la zone d'échantillonnage"));
        subtractButton_ = new QToolButton;
        subtractButton_->setObjectName(QStringLiteral("cafBrushSubtract"));
        subtractButton_->setIcon(icons::get(QStringLiteral("minus")));
        subtractButton_->setToolTip(tr("Soustraire de la zone d'échantillonnage"));
        for (QToolButton* b : {addButton_, subtractButton_}) {
            b->setCheckable(true);
            b->setAutoRaise(true);
            l->addWidget(b);
        }
        connect(addButton_, &QToolButton::clicked, this, [this] { setBrushAdd(true); });
        connect(subtractButton_, &QToolButton::clicked, this, [this] { setBrushAdd(false); });
        l->addWidget(new QLabel(tr("Taille :")));
        size_ = new QSpinBox;
        size_->setObjectName(QStringLiteral("cafBrushSize"));
        size_->setRange(1, 5000);
        size_->setSuffix(tr(" px"));
        l->addWidget(size_);
        connect(size_, &QSpinBox::valueChanged, this, [this](int v) {
            if (syncing_) return;
            brush_ = v;
            if (view_) view_->update();
        });
    }
    bar->addWidget(brushBar_);
    lassoBar_ = new QWidget;
    {
        auto* l = new QHBoxLayout(lassoBar_);
        l->setContentsMargins(0, 0, 0, 0);
        const struct {
            LassoMode mode;
            const char* name;
            const char* icon;
            const char* object;
        } modes[] = {
            {LassoMode::New, QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Nouvelle sélection"), "square", "cafLassoNew"},
            {LassoMode::Add, QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Ajouter à la sélection"), "square-plus", "cafLassoAdd"},
            {LassoMode::Subtract, QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Soustraire de la sélection"), "square-minus", "cafLassoSubtract"},
            {LassoMode::Intersect, QT_TRANSLATE_NOOP("ContentAwareFillDialog", "Sélectionner l'intersection"), "squares-intersect", "cafLassoIntersect"},
        };
        for (size_t i = 0; i < 4; ++i) {
            auto* b = new QToolButton;
            b->setObjectName(QLatin1String(modes[i].object));
            b->setIcon(icons::get(QLatin1String(modes[i].icon)));
            b->setToolTip(tr(modes[i].name));
            b->setCheckable(true);
            b->setAutoRaise(true);
            const LassoMode m = modes[i].mode;
            connect(b, &QToolButton::clicked, this, [this, m] { setLassoMode(m); });
            lassoButtons_[i] = b;
            l->addWidget(b);
        }
        l->addSpacing(8);
        l->addWidget(new QLabel(tr("Contour progressif :")));
        featherSpin_ = new QSpinBox;
        featherSpin_->setObjectName(QStringLiteral("cafFeather"));
        featherSpin_->setRange(0, 1000);
        featherSpin_->setSuffix(tr(" px"));
        featherSpin_->setToolTip(tr("Adoucit le bord du prochain tracé au Lasso"));
        connect(featherSpin_, &QSpinBox::valueChanged, this, [this](int v) {
            if (!syncing_) feather_ = v;
        });
        l->addWidget(featherSpin_);
        antialiasBox_ = new QCheckBox(tr("Lissage"));
        antialiasBox_->setObjectName(QStringLiteral("cafAntialias"));
        connect(antialiasBox_, &QCheckBox::toggled, this, [this](bool on) {
            if (!syncing_) antialias_ = on;
        });
        l->addWidget(antialiasBox_);
        l->addSpacing(8);
        auto* expand = new QPushButton(tr("Dilater"));
        expand->setObjectName(QStringLiteral("cafExpand"));
        auto* contract = new QPushButton(tr("Contracter"));
        contract->setObjectName(QStringLiteral("cafContract"));
        for (QPushButton* b : {expand, contract}) {
            b->setAutoDefault(false);
            l->addWidget(b);
        }
        connect(expand, &QPushButton::clicked, this, [this] { expandFillArea(true); });
        connect(contract, &QPushButton::clicked, this, [this] { expandFillArea(false); });
        l->addWidget(new QLabel(tr("De :")));
        bySpin_ = new QSpinBox;
        bySpin_->setObjectName(QStringLiteral("cafExpandBy"));
        bySpin_->setRange(1, 100);
        bySpin_->setSuffix(tr(" px"));
        connect(bySpin_, &QSpinBox::valueChanged, this, [this](int v) {
            if (!syncing_) by_ = v;
        });
        l->addWidget(bySpin_);
        auto* reset = new QToolButton;
        reset->setObjectName(QStringLiteral("cafResetFillArea"));
        reset->setIcon(icons::get(QStringLiteral("undo-2")));
        reset->setToolTip(tr("Réinitialiser la zone de remplissage"));
        reset->setAutoRaise(true);
        connect(reset, &QToolButton::clicked, this, [this] { resetFillArea(); });
        l->addWidget(reset);
    }
    bar->addWidget(lassoBar_);
    bar->addStretch();

    // Colonne des outils : Brosse d'échantillonnage, Lasso | Main, Zoom
    auto* strip = new QVBoxLayout;
    strip->setSpacing(2);
    for (size_t s = 0; s < 4; ++s) {
        const ToolDef& d = kTools[s];
        auto* b = new QToolButton;
        b->setObjectName(QLatin1String(d.object));
        b->setIcon(icons::get(QLatin1String(d.icon)));
        b->setIconSize(QSize(18, 18));
        b->setToolTip(keys_.caption(tr(d.name), d.command));
        b->setCheckable(true);
        b->setAutoRaise(true);
        const Tool t = d.tool;
        connect(b, &QToolButton::clicked, this, [this, t] { setTool(t); });
        slots_[s] = b;
        strip->addWidget(b);
        if (s == 1) strip->addSpacing(8);
    }
    strip->addStretch();

    view_ = new CafView(this, false);
    view_->onZoom = [this](double z) { updateTitle(z); };
    view_->ants_ = ants_;

    // Panneau Aperçu
    auto* previewPanel = new QGroupBox(tr("Aperçu"));
    previewPanel->setObjectName(QStringLiteral("cafPreviewPanel"));
    {
        auto* l = new QVBoxLayout(previewPanel);
        previewView_ = new CafView(this, true);
        l->addWidget(previewView_, 1);
        auto* row = new QHBoxLayout;
        zoomSpin_ = new QSpinBox;
        zoomSpin_->setObjectName(QStringLiteral("cafPreviewZoom"));
        zoomSpin_->setRange(10, 3200);
        zoomSpin_->setSuffix(tr(" %"));
        zoomSpin_->setKeyboardTracking(false);
        connect(zoomSpin_, &QSpinBox::valueChanged, this, [this](int v) {
            if (!syncing_) previewView_->setZoom(v / 100.0);
        });
        previewView_->onZoom = [this](double z) {
            const bool was = syncing_;
            syncing_ = true;
            zoomSpin_->setValue(static_cast<int>(std::lround(z)));
            syncing_ = was;
        };
        previewStatus_ = new QLabel;
        previewStatus_->setObjectName(QStringLiteral("cafPreviewStatus"));
        previewStatus_->setWordWrap(true);
        row->addWidget(zoomSpin_);
        row->addWidget(previewStatus_, 1);
        progress_ = new QProgressBar;
        progress_->setObjectName(QStringLiteral("cafPreviewProgress"));
        progress_->setAccessibleName(tr("Calcul de l'aperçu…"));
        progress_->setRange(0, 100);
        progress_->setFixedWidth(110);
        progress_->hide();
        row->addWidget(progress_);
        l->addLayout(row);
    }

    // Panneau Remplissage d'après le contenu
    auto* props = new QWidget;
    props->setObjectName(QStringLiteral("cafProperties"));
    auto* pv = new QVBoxLayout(props);
    pv->setContentsMargins(6, 0, 6, 0);
    const auto heading = [this](const QString& title, QToolButton** reset, const char* object) {
        auto* row = new QHBoxLayout;
        auto* label = new QLabel(QStringLiteral("<b>%1</b>").arg(title.toHtmlEscaped()));
        row->addWidget(label, 1);
        if (reset) {
            auto* b = new QToolButton;
            b->setObjectName(QLatin1String(object));
            b->setIcon(icons::get(QStringLiteral("undo-2")));
            b->setToolTip(tr("Réinitialiser"));
            b->setAutoRaise(true);
            row->addWidget(b);
            *reset = b;
        }
        return row;
    };
    {
        // Incrustation de la zone d'échantillonnage : fermée à l'ouverture
        auto* toggle = new QToolButton;
        toggle->setObjectName(QStringLiteral("cafOverlaySection"));
        toggle->setText(tr("Incrustation de la zone d'échantillonnage"));
        toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        toggle->setArrowType(Qt::RightArrow);
        toggle->setCheckable(true);
        toggle->setAutoRaise(true);
        toggle->setStyleSheet(QStringLiteral("font-weight: bold;"));
        pv->addWidget(toggle);
        overlayBody_ = new QWidget;
        auto* f = new QFormLayout(overlayBody_);
        showOverlayBox_ = new QCheckBox(tr("Afficher la zone d'échantillonnage"));
        showOverlayBox_->setObjectName(QStringLiteral("cafShowOverlay"));
        connect(showOverlayBox_, &QCheckBox::toggled, this, [this](bool on) {
            if (!syncing_) setShowOverlay(on);
        });
        f->addRow(showOverlayBox_);
        auto* op = new QWidget;
        auto* ol = new QHBoxLayout(op);
        ol->setContentsMargins(0, 0, 0, 0);
        opacitySlider_ = new QSlider(Qt::Horizontal);
        opacitySlider_->setObjectName(QStringLiteral("cafOpacitySlider"));
        opacitySlider_->setRange(0, 100);
        opacitySpin_ = new QSpinBox;
        opacitySpin_->setObjectName(QStringLiteral("cafOpacity"));
        opacitySpin_->setRange(0, 100);
        opacitySpin_->setSuffix(tr(" %"));
        ol->addWidget(opacitySlider_, 1);
        ol->addWidget(opacitySpin_);
        const auto setOpacity = [this](int v) {
            if (syncing_) return;
            opacity_ = v;
            syncControls();
            rebuildTint();
        };
        connect(opacitySlider_, &QSlider::valueChanged, this, setOpacity);
        connect(opacitySpin_, &QSpinBox::valueChanged, this, setOpacity);
        f->addRow(tr("Opacité :"), op);
        colorButton_ = new QPushButton;
        colorButton_->setObjectName(QStringLiteral("cafOverlayColor"));
        colorButton_->setAutoDefault(false);
        colorButton_->setFixedSize(40, 20);
        connect(colorButton_, &QPushButton::clicked, this, [this] {
            const auto show = [this](const QColor& c) { // PhotoCraft #9886
                overlayColor_ = c;
                syncControls();
                rebuildTint();
            };
            if (const QColor c = ColorPickerDialog::getColor(overlayColor_, this, tr("Couleur"), show); c.isValid()) show(c);
        });
        f->addRow(tr("Couleur :"), colorButton_);
        indicates_ = new QComboBox;
        indicates_->setObjectName(QStringLiteral("cafIndicates"));
        indicates_->addItems({tr("Zone d'échantillonnage"), tr("Zone exclue")});
        connect(indicates_, &QComboBox::currentIndexChanged, this, [this](int i) {
            if (syncing_) return;
            indicatesExcluded_ = i == 1;
            rebuildTint();
        });
        f->addRow(tr("Indique :"), indicates_);
        overlayBody_->hide();
        connect(toggle, &QToolButton::toggled, this, [this, toggle](bool open) {
            toggle->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
            overlayBody_->setVisible(open);
        });
        pv->addWidget(overlayBody_);
    }
    {
        QToolButton* reset = nullptr;
        pv->addLayout(heading(tr("Options de la zone d'échantillonnage"), &reset, "cafResetSampling"));
        connect(reset, &QToolButton::clicked, this, [this] { resetSampling(); });
        auto* row = new QHBoxLayout;
        row->setSpacing(0);
        for (int i = 0; i < 3; ++i) {
            auto* b = new QToolButton;
            b->setObjectName(QStringLiteral("cafSampling%1").arg(QLatin1String(kSamplingIds[i])));
            b->setText(tr(kSamplingNames[i]));
            b->setCheckable(true);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            const auto s = static_cast<img::CafSampling>(i);
            connect(b, &QToolButton::clicked, this, [this, s] { setSampling(s); });
            samplingButtons_[static_cast<size_t>(i)] = b;
            row->addWidget(b);
        }
        pv->addLayout(row);
        sampleAllBox_ = new QCheckBox(tr("Échantillonner tous les calques"));
        sampleAllBox_->setObjectName(QStringLiteral("cafSampleAll"));
        connect(sampleAllBox_, &QCheckBox::toggled, this, [this](bool on) {
            if (!syncing_) setSampleAllLayers(on);
        });
        pv->addWidget(sampleAllBox_);
    }
    {
        QToolButton* reset = nullptr;
        pv->addLayout(heading(tr("Paramètres de remplissage"), &reset, "cafResetFill"));
        connect(reset, &QToolButton::clicked, this, [this] { resetFillSettings(); });
        auto* f = new QFormLayout;
        colorCombo_ = new QComboBox;
        colorCombo_->setObjectName(QStringLiteral("cafColorAdaptation"));
        for (const char* n : kColorNames) colorCombo_->addItem(tr(n));
        connect(colorCombo_, &QComboBox::currentIndexChanged, this, [this](int i) {
            if (!syncing_ && i >= 0) setColorAdaptation(static_cast<img::ColorAdaptation>(i));
        });
        f->addRow(tr("Adaptation des couleurs :"), colorCombo_);
        rotationCombo_ = new QComboBox;
        rotationCombo_->setObjectName(QStringLiteral("cafRotationAdaptation"));
        for (const char* n : kRotationNames) rotationCombo_->addItem(tr(n));
        connect(rotationCombo_, &QComboBox::currentIndexChanged, this, [this](int i) {
            if (!syncing_ && i >= 0) setRotationAdaptation(static_cast<img::RotationAdaptation>(i));
        });
        f->addRow(tr("Adaptation de la rotation :"), rotationCombo_);
        scaleBox_ = new QCheckBox(tr("Mise à l'échelle"));
        scaleBox_->setObjectName(QStringLiteral("cafScale"));
        connect(scaleBox_, &QCheckBox::toggled, this, [this](bool on) {
            if (!syncing_) setScale(on);
        });
        mirrorBox_ = new QCheckBox(tr("Miroir"));
        mirrorBox_->setObjectName(QStringLiteral("cafMirror"));
        connect(mirrorBox_, &QCheckBox::toggled, this, [this](bool on) {
            if (!syncing_) setMirror(on);
        });
        f->addRow(scaleBox_);
        f->addRow(mirrorBox_);
        pv->addLayout(f);
    }
    {
        pv->addLayout(heading(tr("Paramètres de sortie"), nullptr, nullptr));
        auto* f = new QFormLayout;
        outputCombo_ = new QComboBox;
        outputCombo_->setObjectName(QStringLiteral("cafOutput"));
        for (const char* n : kOutputNames) outputCombo_->addItem(tr(n));
        connect(outputCombo_, &QComboBox::currentIndexChanged, this, [this](int i) {
            if (!syncing_ && i >= 0) setOutput(static_cast<Output>(i));
        });
        f->addRow(tr("Sortie vers :"), outputCombo_);
        pv->addLayout(f);
    }
    error_ = new QLabel;
    error_->setObjectName(QStringLiteral("cafError"));
    error_->setWordWrap(true);
    error_->setStyleSheet(QStringLiteral("color: #e05050;"));
    error_->hide();
    pv->addWidget(error_);
    pv->addStretch();
    auto* scroll = new QScrollArea;
    scroll->setWidget(props);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setMinimumWidth(props->sizeHint().width() + 20);

    auto* split = new QSplitter(Qt::Vertical);
    split->addWidget(previewPanel);
    split->addWidget(scroll);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 1);

    // Pied : Réinitialiser, puis OK, Appliquer, Annuler
    auto* resetButton = new QToolButton;
    resetButton->setObjectName(QStringLiteral("cafReset"));
    resetButton->setIcon(icons::get(QStringLiteral("undo-2")));
    resetButton->setToolTip(tr("Réinitialiser"));
    resetButton->setAutoRaise(true);
    connect(resetButton, &QToolButton::clicked, this, [this] { resetAll(); });
    auto* ok = new QPushButton(tr("OK"));
    ok->setObjectName(QStringLiteral("cafOk"));
    ok->setDefault(true);
    auto* applyButton = new QPushButton(tr("Appliquer"));
    applyButton->setObjectName(QStringLiteral("cafApply"));
    applyButton->setAutoDefault(false);
    auto* cancel = new QPushButton(tr("Annuler"));
    cancel->setObjectName(QStringLiteral("cafCancel"));
    cancel->setAutoDefault(false);
    connect(ok, &QPushButton::clicked, this, [this] {
        if (apply()) accept();
    });
    connect(applyButton, &QPushButton::clicked, this, [this] { apply(); });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    auto* bottom = new QHBoxLayout;
    bottom->addWidget(resetButton);
    bottom->addStretch();
    bottom->addWidget(ok);
    bottom->addWidget(applyButton);
    bottom->addWidget(cancel);

    auto* right = new QVBoxLayout;
    right->addWidget(split, 1);
    right->addLayout(bottom);
    auto* middle = new QHBoxLayout;
    middle->addLayout(strip);
    middle->addWidget(view_, 1);
    middle->addLayout(right);
    auto* main = new QVBoxLayout(this);
    main->addLayout(bar);
    main->addLayout(middle, 1);
    view_->setFocus();
}

void ContentAwareFillDialog::syncToolControls()
{
    const bool was = syncing_;
    syncing_ = true;
    for (size_t s = 0; s < 4; ++s) slots_[s]->setChecked(kTools[s].tool == tool_);
    brushBar_->setVisible(tool_ == Tool::Brush);
    lassoBar_->setVisible(tool_ == Tool::Lasso);
    addButton_->setChecked(brushAdd_);
    subtractButton_->setChecked(!brushAdd_);
    size_->setValue(static_cast<int>(std::lround(brush_)));
    for (size_t i = 0; i < 4; ++i) lassoButtons_[i]->setChecked(static_cast<size_t>(lassoMode_) == i);
    featherSpin_->setValue(static_cast<int>(std::lround(feather_)));
    antialiasBox_->setChecked(antialias_);
    bySpin_->setValue(by_);
    syncing_ = was;
    if (view_) view_->updateCursor();
}

void ContentAwareFillDialog::syncControls()
{
    syncing_ = true;
    showOverlayBox_->setChecked(showOverlay_);
    opacitySlider_->setValue(opacity_);
    opacitySpin_->setValue(opacity_);
    colorButton_->setStyleSheet(QStringLiteral("background: %1; border: 1px solid #888;").arg(overlayColor_.name()));
    indicates_->setCurrentIndex(indicatesExcluded_ ? 1 : 0);
    for (size_t i = 0; i < 3; ++i) samplingButtons_[i]->setChecked(static_cast<size_t>(state_.sampling) == i);
    sampleAllBox_->setChecked(sampleAll_);
    colorCombo_->setCurrentIndex(static_cast<int>(color_));
    rotationCombo_->setCurrentIndex(static_cast<int>(rotation_));
    scaleBox_->setChecked(scale_);
    mirrorBox_->setChecked(mirror_);
    outputCombo_->setCurrentIndex(static_cast<int>(output_));
    syncing_ = false;
    syncToolControls();
}

// --- Image, plan et teinte ---

void ContentAwareFillDialog::refreshImage()
{
    img::Document proxy = session_->doc();
    proxy.clearSelection();
    if (k_ > 1) img::resizeDocument(proxy, pw_, ph_, img::Resample::Bilinear);
    image_ = QImage(pw_, ph_, QImage::Format_RGBA8888_Premultiplied);
    proxy.composite({0, 0, pw_, ph_}, image_.bits(), image_.bytesPerLine());
    input_.reset();
}

const Session::CafInput& ContentAwareFillDialog::input()
{
    if (!input_ || inputAll_ != sampleAll_) {
        input_ = session_->contentAwareInput(layer_, sampleAll_);
        inputAll_ = sampleAll_;
    }
    return *input_;
}

bool ContentAwareFillDialog::replan(std::string* why)
{
    // Le plan sans les traits ; Personnalisée part de la fenêtre de Rectangulaire et d'une zone vide
    img::CafRequest rq = request();
    rq.strokes.clear();
    const bool custom = rq.sampling == img::CafSampling::Custom;
    if (custom) rq.sampling = img::CafSampling::Rectangular;
    const Session::CafInput& in = input();
    std::string error;
    const std::optional<img::CafPlan> plan = img::contentAwarePlan(in.layer, in.sample, in.selection, in.canvas, rq, &error, nullptr, false);
    if (!plan) {
        if (why) *why = error;
        return false;
    }
    window_ = plan->window;
    planRect_ = plan->rect;
    basePx_.assign(static_cast<size_t>(pw_) * ph_, 0);
    holePx_.assign(basePx_.size(), 0);
    for (int py = 0; py < ph_; ++py)
        for (int px = 0; px < pw_; ++px) {
            const int x = static_cast<int>(std::floor((px + 0.5) * k_)), y = static_cast<int>(std::floor((py + 0.5) * k_));
            if (!planRect_.contains(x, y)) continue;
            const size_t i = static_cast<size_t>(y - planRect_.y) * planRect_.w + (x - planRect_.x), o = static_cast<size_t>(py) * pw_ + px;
            basePx_[o] = custom ? 0 : plan->base[i];
            holePx_[o] = plan->hole[i];
        }
    ants_ = img::outline(img::Mask::fromBytes(pw_, ph_, [&] {
        std::vector<uint8_t> v(holePx_.size());
        for (size_t i = 0; i < v.size(); ++i) v[i] = holePx_[i] ? 255 : 0;
        return v;
    }().data(), pw_));
    if (view_) view_->ants_ = ants_;
    restate();
    return true;
}

img::SamplingStroke ContentAwareFillDialog::proxyStroke(const img::SamplingStroke& s) const
{
    img::SamplingStroke p = s;
    p.size = s.size / k_;
    for (auto& pt : p.points) pt = {pt[0] / k_, pt[1] / k_};
    return p;
}

void ContentAwareFillDialog::restate()
{
    mask_ = basePx_;
    std::vector<img::SamplingStroke> strokes;
    for (const auto& s : state_.strokes) strokes.push_back(proxyStroke(s));
    img::paintStrokes(mask_, {0, 0, pw_, ph_}, strokes);
    rebuildTint();
}

void ContentAwareFillDialog::rebuildTint()
{
    // La zone d'échantillonnage (ou ce qui en est exclu, hors de la zone de remplissage) dans la couleur choisie
    const std::vector<uint8_t>& m = gesture_ && gesture_->tool == Tool::Brush ? liveMask_ : mask_;
    tint_ = QImage(pw_, ph_, QImage::Format_RGBA8888_Premultiplied);
    tint_.fill(Qt::transparent);
    const double a = opacity_ / 100.0;
    const uint8_t r = static_cast<uint8_t>(std::lround(overlayColor_.red() * a)), g = static_cast<uint8_t>(std::lround(overlayColor_.green() * a)),
                  b = static_cast<uint8_t>(std::lround(overlayColor_.blue() * a)), al = static_cast<uint8_t>(std::lround(255 * a));
    for (int y = 0; y < ph_; ++y) {
        uint8_t* px = tint_.scanLine(y);
        for (int x = 0; x < pw_; ++x, px += 4) {
            const size_t i = static_cast<size_t>(y) * pw_ + x;
            if (m.size() != holePx_.size() || holePx_[i]) continue;
            if ((m[i] != 0) == indicatesExcluded_) continue;
            px[0] = r, px[1] = g, px[2] = b, px[3] = al;
        }
    }
    if (view_) view_->update();
}

// --- Session ---

bool ContentAwareFillDialog::settle()
{
    if (history_[pos_] == state_) return false;
    history_.resize(pos_ + 1);
    history_.push_back(state_);
    pos_ = history_.size() - 1;
    return true;
}

void ContentAwareFillDialog::undo()
{
    if (gesture_) return;
    if (pos_ == 0) return;
    state_ = history_[--pos_];
    setError({});
    replan();
    syncControls();
    schedulePreview();
}

void ContentAwareFillDialog::redo()
{
    if (gesture_ || pos_ + 1 >= history_.size()) return;
    state_ = history_[++pos_];
    setError({});
    replan();
    syncControls();
    schedulePreview();
}

void ContentAwareFillDialog::setError(const QString& text)
{
    error_->setText(text);
    error_->setVisible(!text.isEmpty());
}

QString ContentAwareFillDialog::errorText() const { return error_->text(); }

void ContentAwareFillDialog::setHint(const QString& text) { previewStatus_->setText(text); }

QString ContentAwareFillDialog::hintText() const { return previewStatus_->text(); }

bool ContentAwareFillDialog::addStroke(img::SamplingStroke s)
{
    const QLocale loc;
    if (state_.strokes.size() >= kMaxStrokes) {
        setError(tr("au plus %1 traits de la Brosse d'échantillonnage : annulez-en quelques-uns, ou réinitialisez").arg(loc.toString(qulonglong(kMaxStrokes))));
        return false;
    }
    if (pointsIn(state_) + s.points.size() > kMaxPoints) {
        setError(tr("au plus %1 points dans la session : annulez-en quelques-uns, ou réinitialisez").arg(loc.toString(qulonglong(kMaxPoints))));
        return false;
    }
    setError({});
    state_.strokes.push_back(std::move(s));
    settle();
    restate();
    schedulePreview();
    return true;
}

bool ContentAwareFillDialog::addEdit(img::CafFillEdit e)
{
    const QLocale loc;
    if (state_.edits.size() >= kMaxEdits) {
        setError(tr("au plus %1 retouches de la zone de remplissage : annulez-en quelques-unes, ou réinitialisez").arg(loc.toString(qulonglong(kMaxEdits))));
        return false;
    }
    if (pointsIn(state_) + e.points.size() > kMaxPoints) {
        setError(tr("au plus %1 points dans la session : annulez-en quelques-uns, ou réinitialisez").arg(loc.toString(qulonglong(kMaxPoints))));
        return false;
    }
    state_.edits.push_back(std::move(e));
    std::string why;
    if (!replan(&why)) {
        // Refusée (la zone de remplissage serait vide) : la retouche part, la raison reste affichée
        state_.edits.pop_back();
        replan();
        setError(QString::fromStdString(why));
        return false;
    }
    setError({});
    settle();
    schedulePreview();
    return true;
}

void ContentAwareFillDialog::setSampling(img::CafSampling s)
{
    const bool custom = s == img::CafSampling::Custom;
    // Choisir Personnalisée (même de nouveau) vide la zone et demande la Brosse d'échantillonnage (#14249)
    if (s == state_.sampling && !custom) {
        syncControls();
        return;
    }
    state_.sampling = s;
    if (custom) state_.strokes.clear();
    setError({});
    settle();
    replan();
    if (custom) {
        setTool(Tool::Brush);
        setBrushAdd(true);
    }
    syncControls();
    schedulePreview();
    if (custom && !QSettings().value(QStringLiteral("contentAwareFill/skipCustomAlert")).toBool()) {
        auto* box = new QMessageBox(QMessageBox::Information, tr("Imagine"),
                                    tr("Utilisez l'outil Brosse d'échantillonnage pour ajouter des zones à la zone d'échantillonnage afin de remplir la région sélectionnée."),
                                    QMessageBox::Ok, this);
        box->setObjectName(QStringLiteral("cafCustomAlert"));
        box->setAttribute(Qt::WA_DeleteOnClose);
        auto* skip = new QCheckBox(tr("Ne plus afficher"));
        box->setCheckBox(skip);
        connect(box, &QMessageBox::finished, box, [skip] {
            if (skip->isChecked()) QSettings().setValue(QStringLiteral("contentAwareFill/skipCustomAlert"), true);
        });
        box->open();
    }
}

void ContentAwareFillDialog::setSampleAllLayers(bool on)
{
    if (on == sampleAll_) return;
    sampleAll_ = on;
    replan();
    syncControls();
    schedulePreview();
}

void ContentAwareFillDialog::fillChanged()
{
    syncControls();
    schedulePreview();
}

void ContentAwareFillDialog::setColorAdaptation(img::ColorAdaptation c)
{
    color_ = c;
    fillChanged();
}

void ContentAwareFillDialog::setRotationAdaptation(img::RotationAdaptation r)
{
    rotation_ = r;
    fillChanged();
}

void ContentAwareFillDialog::setScale(bool on)
{
    scale_ = on;
    fillChanged();
}

void ContentAwareFillDialog::setMirror(bool on)
{
    mirror_ = on;
    fillChanged();
}

void ContentAwareFillDialog::setOutput(Output o)
{
    output_ = o;
    syncControls();
}

void ContentAwareFillDialog::setShowOverlay(bool on)
{
    showOverlay_ = on;
    syncControls();
    if (view_) view_->update();
}

void ContentAwareFillDialog::resetSampling()
{
    state_.sampling = img::CafSampling::Auto;
    state_.strokes.clear();
    sampleAll_ = false;
    setError({});
    settle();
    replan();
    syncControls();
    schedulePreview();
}

void ContentAwareFillDialog::resetFillSettings()
{
    color_ = img::ColorAdaptation::Default;
    rotation_ = img::RotationAdaptation::None;
    scale_ = mirror_ = false;
    fillChanged();
}

void ContentAwareFillDialog::resetFillArea()
{
    if (state_.edits.empty()) return;
    state_.edits.clear();
    setError({});
    settle();
    replan();
    schedulePreview();
}

void ContentAwareFillDialog::resetAll()
{
    gesture_.reset();
    state_ = State{};
    sampleAll_ = false;
    color_ = img::ColorAdaptation::Default;
    rotation_ = img::RotationAdaptation::None;
    scale_ = mirror_ = false;
    output_ = Output::NewLayer;
    setError({});
    settle();
    replan();
    syncControls();
    schedulePreview();
}

void ContentAwareFillDialog::expandFillArea(bool grow)
{
    img::CafFillEdit e;
    e.op = grow ? Op::Expand : Op::Contract;
    e.by = by_;
    addEdit(std::move(e));
}

img::CafRequest ContentAwareFillDialog::request() const
{
    img::CafRequest rq;
    rq.sampling = state_.sampling;
    rq.color = color_;
    rq.rotation = rotation_;
    rq.scale = scale_;
    rq.mirror = mirror_;
    rq.edits = state_.edits;
    rq.strokes = state_.strokes;
    return rq;
}

bool ContentAwareFillDialog::apply()
{
    stopPreview();
    const img::CafRequest rq = request();
    // Personnalisée sans rien à échantillonner : l'indication, pas une erreur
    if (rq.sampling == img::CafSampling::Custom && !addsSomething(rq.strokes)) {
        setError({});
        setHint(tr(kCustomHint));
        schedulePreview();
        return false;
    }
    QString why;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const uint64_t before = session_->history().stateId(session_->history().index());
    bool ok = false;
    {
        const Session::Later later(session_);
        ok = session_->contentAwareFillWorkspace(layer_, rq, output_, sampleAll_, &why);
    }
    QApplication::restoreOverrideCursor();
    if (session_->isWholeLate()) {
        // Le calcul finit dans un autre fil ; sa boîte d'avancement est au-dessus de celle-ci (PhotoCraft #22244)
        QEventLoop wait;
        connect(session_, &Session::wholeEnded, &wait, &QEventLoop::quit, Qt::QueuedConnection);
        wait.exec();
        session_->finishLate();
        if (session_->history().stateId(session_->history().index()) == before) { // abandonné : l'espace de travail reste ouvert
            schedulePreview();
            return false;
        }
    }
    if (!ok) {
        setError(why);
        schedulePreview();
        return false;
    }
    applied_ = true;
    fills_.push_back(img::atn::contentFillOp(rq, sampleAll_, static_cast<int>(output_)));
    {
        QSettings st;
        st.beginGroup(QStringLiteral("contentAwareFill/filled"));
        st.setValue(QStringLiteral("known"), true);
        st.setValue(QStringLiteral("sampling"), QString::fromLatin1(kSamplingIds[static_cast<int>(rq.sampling)]));
        st.setValue(QStringLiteral("sampleAllLayers"), sampleAll_);
        st.setValue(QStringLiteral("color"), static_cast<int>(rq.color));
        st.setValue(QStringLiteral("rotation"), static_cast<int>(rq.rotation));
        st.setValue(QStringLiteral("scale"), rq.scale);
        st.setValue(QStringLiteral("mirror"), rq.mirror);
        st.setValue(QStringLiteral("output"), QString::fromLatin1(kOutputIds[static_cast<int>(output_)]));
    }
    setError({});
    // Le document a changé : l'image visible, le plan et l'aperçu sont refaits
    refreshImage();
    replan();
    schedulePreview();
    return true;
}

void ContentAwareFillDialog::done(int r)
{
    stopPreview();
    saveSettings();
    QDialog::done(r);
}

// --- Outils ---

void ContentAwareFillDialog::setTool(Tool t)
{
    if (t != tool_) gesture_.reset();
    tool_ = t;
    syncToolControls();
}

void ContentAwareFillDialog::setBrushSize(double v)
{
    if (!std::isfinite(v)) return;
    brush_ = std::clamp(std::round(v), 1.0, 5000.0);
    syncToolControls();
}

void ContentAwareFillDialog::setBrushAdd(bool add)
{
    brushAdd_ = add;
    syncToolControls();
}

void ContentAwareFillDialog::setLassoMode(LassoMode m)
{
    lassoMode_ = m;
    syncToolControls();
}

void ContentAwareFillDialog::setExpandBy(int v)
{
    by_ = std::clamp(v, 1, 100);
    syncToolControls();
}

void ContentAwareFillDialog::press(QPointF doc, Qt::KeyboardModifiers mods)
{
    const bool alt = mods & Qt::AltModifier, shift = mods & Qt::ShiftModifier;
    if (tool_ == Tool::Brush) {
        gesture_ = Gesture{Tool::Brush, brushAdd_ != alt, Op::Add, {doc}};
        liveMask_ = mask_;
        img::paintStrokes(liveMask_, {0, 0, pw_, ph_}, {proxyStroke({gesture_->add, brush_, {{doc.x(), doc.y()}}})});
        rebuildTint();
        return;
    }
    if (tool_ != Tool::Lasso) return;
    // Maj ajoute, Alt soustrait, les deux : intersection ; sinon le mode de la barre d'options
    Op op = lassoMode_ == LassoMode::New ? Op::New : lassoMode_ == LassoMode::Add ? Op::Add : lassoMode_ == LassoMode::Subtract ? Op::Subtract : Op::Intersect;
    if (shift && alt) op = Op::Intersect;
    else if (shift) op = Op::Add;
    else if (alt) op = Op::Subtract;
    gesture_ = Gesture{Tool::Lasso, true, op, {doc}};
}

void ContentAwareFillDialog::move(QPointF doc)
{
    if (!gesture_) return;
    std::vector<QPointF>& pts = gesture_->points;
    const double step = gesture_->tool == Tool::Brush ? std::max(brush_ / 8, 1.0) : kFreehandStep;
    if (std::hypot(doc.x() - pts.back().x(), doc.y() - pts.back().y()) < step) return;
    const QPointF last = pts.back();
    pts.push_back(doc);
    if (gesture_->tool == Tool::Brush) {
        img::paintStrokes(liveMask_, {0, 0, pw_, ph_}, {proxyStroke({gesture_->add, brush_, {{last.x(), last.y()}, {doc.x(), doc.y()}}})});
        rebuildTint();
    }
}

void ContentAwareFillDialog::release(QPointF doc)
{
    if (!gesture_) return;
    move(doc);
    const Gesture g = std::move(*gesture_);
    gesture_.reset();
    liveMask_.clear();
    if (g.tool == Tool::Brush) {
        img::SamplingStroke s;
        s.add = g.add;
        s.size = brush_;
        for (const QPointF& p : g.points) s.points.push_back({p.x(), p.y()});
        if (!addStroke(std::move(s))) rebuildTint();
        return;
    }
    if (g.points.size() < 3) return;
    img::CafFillEdit e;
    e.op = g.op;
    e.feather = static_cast<float>(feather_);
    e.antialias = antialias_;
    for (const QPointF& p : g.points) e.points.push_back({p.x(), p.y()});
    addEdit(std::move(e));
}

// --- Touches ---

bool ContentAwareFillDialog::handleKey(int key, Qt::KeyboardModifiers mods, bool press, bool autoRepeat)
{
    if (!press) {
        if (key == Qt::Key_Space && !autoRepeat) {
            view_->setSpace(false);
            return true;
        }
        return false;
    }
    if (key == Qt::Key_Escape && gesture_) {
        gesture_.reset();
        liveMask_.clear();
        rebuildTint();
        return true;
    }
    if (const QStringList ids = keys_.commands(key, mods); !ids.isEmpty()) {
        runCommand(ids);
        return true;
    }
    if (key == Qt::Key_Space && !autoRepeat) {
        view_->setSpace(true);
        return true;
    }
    mods &= ~Qt::KeypadModifier;
    if (mods & Qt::ControlModifier) {
        if (key == Qt::Key_0) {
            view_->fit();
            return true;
        }
        if (key == Qt::Key_Plus || key == Qt::Key_Equal) {
            view_->zoomAt(QPointF(view_->width() / 2.0, view_->height() / 2.0), 2);
            return true;
        }
        if (key == Qt::Key_Minus) {
            view_->zoomAt(QPointF(view_->width() / 2.0, view_->height() / 2.0), 0.5);
            return true;
        }
        return false;
    }
    return false;
}

void ContentAwareFillDialog::runCommand(const QStringList& ids)
{
    // Les outils d'une même touche alternent
    std::vector<Tool> tools;
    for (const ToolDef& d : kTools)
        if (ids.contains(QLatin1String(d.command))) tools.push_back(d.tool);
    if (!tools.empty()) {
        const auto current = std::ranges::find(tools, tool_);
        setTool(current == tools.end() || current + 1 == tools.end() ? tools.front() : *(current + 1));
        return;
    }
    const QString id = ids.first();
    const bool larger = id == QLatin1String("fill.larger");
    if (larger || id == QLatin1String("fill.smaller")) {
        // De 5 en 5 entre 10 et 100 pixels, de 10 % au-delà (d'au moins un pixel)
        if (tool_ != Tool::Brush) return;
        const double s = brush_;
        if (larger) setBrushSize(s >= 10 && s < 100 ? s + 5 : std::max(s * 1.1, s + 1));
        else setBrushSize(s > 10 && s <= 100 ? s - 5 : std::min(s * 0.9, s - 1));
        view_->update();
    } else if (id == QLatin1String("fill.cycle_tool_mode")) {
        if (tool_ == Tool::Brush) setBrushAdd(!brushAdd_);
        else if (tool_ == Tool::Lasso) setLassoMode(static_cast<LassoMode>((static_cast<int>(lassoMode_) + 1) % 4));
    } else if (id == QLatin1String("fill.hide_tint")) {
        hideTint_ = !hideTint_;
        view_->update();
    }
}

void ContentAwareFillDialog::keyPressEvent(QKeyEvent* e)
{
    const bool own = !keys_.commands(e->key(), e->modifiers()).isEmpty(); // une touche donnée à l'espace passe avant
    if (!own && e->matches(QKeySequence::Undo)) {
        undo();
        return;
    }
    if (!own && e->matches(QKeySequence::Redo)) {
        redo();
        return;
    }
    if (QWidget* f = focusWidget(); f && (qobject_cast<QAbstractSpinBox*>(f) || qobject_cast<QLineEdit*>(f)) && e->key() != Qt::Key_Escape) {
        QDialog::keyPressEvent(e);
        return;
    }
    if (handleKey(e->key(), e->modifiers(), true, e->isAutoRepeat())) return;
    QDialog::keyPressEvent(e);
}

void ContentAwareFillDialog::keyReleaseEvent(QKeyEvent* e)
{
    if (handleKey(e->key(), e->modifiers(), false, e->isAutoRepeat())) return;
    QDialog::keyReleaseEvent(e);
}

// --- Aperçu ---

void ContentAwareFillDialog::schedulePreview()
{
    if (job_) {
        job_->cancel = true;
        pending_ = true;
        progress_->setValue(0);
        return;
    }
    startPreview();
}

void ContentAwareFillDialog::startPreview()
{
    pending_ = false;
    const img::CafRequest rq = request();
    // Personnalisée sans trait qui ajoute : l'image sans remplissage, avec l'indication (#10621)
    if (rq.sampling == img::CafSampling::Custom && !addsSomething(rq.strokes)) {
        unfilled_ = true;
        progress_->hide();
        if (previewStatus_) setHint(tr(kCustomHint));
        if (previewView_) previewView_->update();
        return;
    }
    if (previewStatus_) setHint(tr("Calcul de l'aperçu…"));
    const int run = ++runs_;
    progress_->setValue(0);
    progress_->show();
    job_ = std::make_unique<Job>();
    Job* job = job_.get();
    job->thread = std::thread(img::withColorSettings([this, job, run, in = input(), rq] {
        auto r = std::make_shared<PreviewResult>();
        std::string why;
        const std::optional<img::CafPlan> plan = img::contentAwarePlan(in.layer, in.sample, in.selection, in.canvas, rq, &why, &job->cancel);
        if (job->cancel) {
            r->cancelled = true;
        } else if (!plan) {
            r->error = QString::fromStdString(why);
        } else if (!plan->hasSource()) {
            if (rq.sampling == img::CafSampling::Custom) r->unfilled = true;
            else r->error = QString::fromStdString(img::kCafNothingToSample);
        } else {
            const auto progress = [this, run](int percent) {
                QMetaObject::invokeMethod(this, [this, run, percent] {
                    if (run == runs_ && job_ && !job_->cancel) progress_->setValue(std::min(percent, 99));
                }, Qt::QueuedConnection);
            };
            const std::vector<float> filled = img::contentAwareFilled(*plan, &job->cancel, progress);
            if (job->cancel || filled.empty()) {
                r->cancelled = true;
            } else {
                // Ce qu'Appliquer écrit : le calque rempli sur le rectangle du plan
                img::Plane shown = in.layer;
                img::writeContentAwareFill(shown, *plan, filled);
                const img::Rect rect = plan->rect;
                QImage im(rect.w, rect.h, QImage::Format_RGBA8888_Premultiplied);
                for (int y = 0; y < rect.h; ++y) {
                    uint8_t* row = im.scanLine(y);
                    for (int x = 0; x < rect.w; ++x) {
                        const img::Rgba8 p = shown.pixelAt(rect.x + x, rect.y + y);
                        row[x * 4] = p.r, row[x * 4 + 1] = p.g, row[x * 4 + 2] = p.b, row[x * 4 + 3] = p.a;
                    }
                }
                if (std::max(rect.w, rect.h) > kPreviewSide) r->small = im.scaled(kPreviewSide, kPreviewSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                r->image = std::move(im);
                r->rect = rect;
            }
        }
        QMetaObject::invokeMethod(this, [this, run, r] { finishPreview(run, r); }, Qt::QueuedConnection);
    }));
}

void ContentAwareFillDialog::finishPreview(int run, std::shared_ptr<PreviewResult> r)
{
    // Appliquer peut avoir lancé un autre calcul avant la livraison du résultat précédent.
    if (!job_ || run != runs_) return;
    const bool cancelled = job_->cancel || r->cancelled;
    job_->thread.join();
    job_.reset();
    if (pending_) {
        startPreview();
        return;
    }
    if (!cancelled && !r->image.isNull()) progress_->setValue(100);
    progress_->hide();
    if (cancelled) return;
    unfilled_ = r->unfilled;
    if (r->unfilled) {
        setHint(tr(kCustomHint));
    } else if (!r->error.isEmpty()) {
        preview_ = {};
        smallPreview_ = {};
        setHint(r->error);
    } else {
        preview_ = std::move(r->image);
        smallPreview_ = std::move(r->small);
        previewRect_ = r->rect;
        setHint({});
    }
    if (previewView_) previewView_->update();
}

void ContentAwareFillDialog::stopPreview()
{
    pending_ = false;
    if (progress_) progress_->hide();
    if (!job_) return;
    job_->cancel = true;
    job_->thread.join();
    job_.reset();
}

void ContentAwareFillDialog::waitPreview()
{
    while (job_ || pending_) {
        if (job_ && job_->thread.joinable()) {
            // Le résultat arrive par la boucle d'événements
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            continue;
        }
        if (pending_) startPreview();
    }
}

bool runContentAwareFill(QWidget* parent, Session* session, const std::optional<img::atn::Op>& given, std::vector<img::atn::Op>* done)
{
    ContentAwareFillDialog dlg(parent, session);
    if (given && given->kind == img::atn::Op::Kind::ContentFill) {
        if (const auto rq = img::atn::contentFill(*given)) {
            dlg.setSettings(*rq, given->v[1] != 0, static_cast<ContentAwareFillDialog::Output>(static_cast<int>(given->v[5])));
        } else {
            const ContentFillMemory m = rememberedContentFill();
            dlg.setSettings(m.request, m.sampleAll.value_or(false), m.output);
        }
    }
    const bool accepted = dlg.exec() == QDialog::Accepted;
    if (done) *done = dlg.fills();
    return accepted;
}
