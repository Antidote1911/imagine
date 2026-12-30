#include "selectmaskdialog.h"
#include "antsbrush.h"
#include "colorpicker.h"
#include "fullwindow.h"
#include "preferences.h"
#include "screenzoom.h"

#include "icons.h"

#include "core/colormanage.h"
#include "core/geometry.h"
#include "core/layermask.h"
#include "undokeys.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPromise>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QThreadPool>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {

SelectMaskDialog* gCurrent = nullptr;

using Tool = SelectMaskDialog::Tool;
using View = SelectMaskDialog::View;
using Output = SelectMaskDialog::Output;

constexpr int kProxySide = 1600; // plus grand côté de la copie réduite de l'aperçu, hors Aperçu haute qualité
constexpr double kFreehandStep = 0.5;
constexpr double kClickSlop = 4;    // points d'écran : en deçà, le tracé de Sélection d'objet est un clic
constexpr double kCloseReach = 6;   // points d'écran : un clic aussi près du premier sommet ferme le polygone

struct ToolDef {
    Tool tool;
    const char* name;
    const char* icon;
    const char* command; // sa touche (taskspacekeys.h)
    const char* object;
};
const ToolDef kTools[] = {
    {Tool::Quick, QT_TRANSLATE_NOOP("SelectMaskDialog", "Outil Sélection rapide"), "quick-selection", "selectMask.quick", "selectMaskQuick"},
    {Tool::RefineEdge, QT_TRANSLATE_NOOP("SelectMaskDialog", "Outil Pinceau Améliorer le contour"), "sparkles", "selectMask.refine_edge", "selectMaskRefineEdge"},
    {Tool::Brush, QT_TRANSLATE_NOOP("SelectMaskDialog", "Outil Pinceau"), "brush", "selectMask.brush", "selectMaskBrush"},
    {Tool::Object, QT_TRANSLATE_NOOP("SelectMaskDialog", "Outil Sélection d'objet"), "square-dashed-mouse-pointer", "selectMask.object", "selectMaskObject"},
    {Tool::Lasso, QT_TRANSLATE_NOOP("SelectMaskDialog", "Outil Lasso"), "lasso", "selectMask.lasso", "selectMaskLasso"},
    {Tool::PolygonalLasso, QT_TRANSLATE_NOOP("SelectMaskDialog", "Outil Lasso polygonal"), "lasso-polygon", "selectMask.polygonal_lasso", "selectMaskPolygonalLasso"},
    {Tool::Hand, QT_TRANSLATE_NOOP("SelectMaskDialog", "Outil Main"), "hand", "selectMask.hand", "selectMaskHand"},
    {Tool::Zoom, QT_TRANSLATE_NOOP("SelectMaskDialog", "Outil Zoom"), "zoom-in", "selectMask.zoom", "selectMaskZoom"},
};
const ToolDef& toolDef(Tool t) { return kTools[static_cast<int>(t)]; }

// Les emplacements de la colonne : W (Sélection rapide, Sélection d'objet), R, B, L (Lasso, Lasso polygonal), H, Z
int slotOf(Tool t)
{
    switch (t) {
    case Tool::Quick:
    case Tool::Object: return 0;
    case Tool::RefineEdge: return 1;
    case Tool::Brush: return 2;
    case Tool::Lasso:
    case Tool::PolygonalLasso: return 3;
    case Tool::Hand: return 4;
    case Tool::Zoom: return 5;
    }
    return 0;
}

bool brushes(Tool t) { return t == Tool::Quick || t == Tool::RefineEdge || t == Tool::Brush; }
bool edits(Tool t) { return t != Tool::Hand && t != Tool::Zoom; }
int sizeIndex(Tool t) { return t == Tool::Quick ? 0 : t == Tool::RefineEdge ? 1 : 2; }

struct ViewDef {
    const char* name;
    const char* command; // sa touche (taskspacekeys.h)
    bool opacity; // l'affichage a une opacité (Pelure d'oignon, Incrustation, Sur fond noir, Sur fond blanc)
    const char* id;
};
const ViewDef kViews[] = {
    {QT_TRANSLATE_NOOP("SelectMaskDialog", "Pelure d'oignon"), "maskView.onion_skin", true, "onionSkin"},
    {QT_TRANSLATE_NOOP("SelectMaskDialog", "Tracés de sélection"), "maskView.marching_ants", false, "marchingAnts"},
    {QT_TRANSLATE_NOOP("SelectMaskDialog", "Incrustation"), "maskView.overlay", true, "overlay"},
    {QT_TRANSLATE_NOOP("SelectMaskDialog", "Sur fond noir"), "maskView.on_black", true, "onBlack"},
    {QT_TRANSLATE_NOOP("SelectMaskDialog", "Sur fond blanc"), "maskView.on_white", true, "onWhite"},
    {QT_TRANSLATE_NOOP("SelectMaskDialog", "Noir et blanc"), "maskView.black_and_white", false, "blackWhite"},
    {QT_TRANSLATE_NOOP("SelectMaskDialog", "Sur les calques"), "maskView.on_layers", false, "onLayers"},
};

struct OutputDef {
    Output output;
    const char* name;
    const char* id;
};
const OutputDef kOutputs[] = {
    {Output::Selection, QT_TRANSLATE_NOOP("SelectMaskDialog", "Sélection"), "selection"},
    {Output::LayerMask, QT_TRANSLATE_NOOP("SelectMaskDialog", "Masque de fusion"), "layerMask"},
    {Output::NewLayer, QT_TRANSLATE_NOOP("SelectMaskDialog", "Nouveau calque"), "newLayer"},
    {Output::NewLayerWithMask, QT_TRANSLATE_NOOP("SelectMaskDialog", "Nouveau calque avec masque de fusion"), "newLayerWithMask"},
    {Output::NewDocument, QT_TRANSLATE_NOOP("SelectMaskDialog", "Nouveau document"), "newDocument"},
    {Output::NewDocumentWithMask, QT_TRANSLATE_NOOP("SelectMaskDialog", "Nouveau document avec masque de fusion"), "newDocumentWithMask"},
};
// Décontaminer les couleurs fait de nouveaux pixels : seules les sorties Nouveau calque et Nouveau document restent
bool allowed(Output o, bool decontaminate) { return !decontaminate || (o != Output::Selection && o != Output::LayerMask); }

img::PointF toPoint(QPointF p) { return {static_cast<float>(p.x()), static_cast<float>(p.y())}; }
std::vector<img::PointF> toPoints(const std::vector<QPointF>& v)
{
    std::vector<img::PointF> out;
    out.reserve(v.size());
    for (const QPointF& p : v) out.push_back(toPoint(p));
    return out;
}

img::RefineParams paramsOf(const SelectMaskDialog::Refine& r)
{
    img::RefineParams p;
    p.radius = static_cast<float>(r.radius);
    p.smartRadius = r.smartRadius;
    p.smooth = static_cast<float>(r.smooth);
    p.feather = static_cast<float>(r.feather);
    p.contrast = static_cast<float>(r.contrast);
    p.shiftEdge = static_cast<float>(r.shiftEdge);
    return p;
}

// Les traits réduits de k pour l'aperçu (diamètre d'au moins un pixel)
std::vector<img::EdgeStroke> scaledStrokes(const std::vector<img::EdgeStroke>& strokes, int k)
{
    std::vector<img::EdgeStroke> out = strokes;
    const float f = static_cast<float>(std::max(k, 1));
    for (img::EdgeStroke& s : out) {
        s.size = std::max(s.size / f, 1.0f);
        for (img::PointF& p : s.points) p = {p.x / f, p.y / f};
    }
    return out;
}

} // namespace

// --- Vue ---

class SelectMaskView : public QWidget {
public:
    explicit SelectMaskView(SelectMaskDialog* dlg) : dlg_(dlg)
    {
        setObjectName(QStringLiteral("selectMaskView"));
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setMinimumSize(480, 360);
        setAttribute(Qt::WA_OpaquePaintEvent);
        antsTimer_.setInterval(kAntsStepMs);
        QObject::connect(&antsTimer_, &QTimer::timeout, this, [this] {
            antsPhase_ = (antsPhase_ + 1) & 7;
            update();
        });
    }

    QPointF toView(QPointF doc) const { return origin_ + doc * scale_; }
    QPointF toDoc(QPointF v) const { return (v - origin_) / scale_; }
    double scale() const { return scale_; }
    void fit()
    {
        const QSizeF doc(dlg_->documentWidth(), dlg_->documentHeight());
        if (doc.isEmpty() || width() < 10) return;
        scale_ = std::min({(width() - 20) / doc.width(), (height() - 20) / doc.height(), screenzoom::scale(1, *this)});
        origin_ = QPointF((width() - doc.width() * scale_) / 2, (height() - doc.height() * scale_) / 2);
        fitted_ = true;
        changed();
    }
    void zoomAt(QPointF at, double factor)
    {
        const QPointF doc = toDoc(at);
        scale_ = screenzoom::scale(std::clamp(screenzoom::shown(scale_ * factor, *this), 0.01, 32.0), *this);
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
        const Tool t = dlg_->tool();
        if (space_ || t == Tool::Hand) setCursor(panning_ ? Qt::ClosedHandCursor : Qt::OpenHandCursor);
        else if (brushes(t)) setCursor(Qt::BlankCursor);
        else setCursor(Qt::CrossCursor);
        update();
    }
    bool resizing() const { return resizing_; }

protected:
    void changed()
    {
        dlg_->updateTitle(screenzoom::shown(scale_, *this) * 100);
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
        const QImage& img = dlg_->preview();
        const int k = dlg_->reduction();
        p.setRenderHint(QPainter::SmoothPixmapTransform, screenzoom::shown(scale_, *this) * k < 2);
        if (!img.isNull()) p.drawImage(QRectF(origin_, QSizeF(img.width() * k, img.height() * k) * scale_), img);
        // Tracés de sélection : le contour de la sélection améliorée
        if (!dlg_->ants().empty()) {
            p.setRenderHint(QPainter::Antialiasing, false);
            // Animés et sans rupture d'un pixel à l'autre, comme dans l'image (PhotoCraft #10506)
            const AntsScale ants(p);
            const QBrush brush = ants.brush();
            p.setBrushOrigin(antsPhase_ * ants.line, 0);
            const QRect clip = ants.to.mapRect(QRectF(rect())).toAlignedRect();
            for (const img::Edge& e : dlg_->ants())
                if (const QRect r = ants.edge(dlg_->antPoint(e.x0, e.y0), dlg_->antPoint(e.x1, e.y1), scale_, origin_); r.intersects(clip)) p.fillRect(r, brush);
            if (!antsTimer_.isActive()) antsTimer_.start();
        } else {
            antsTimer_.stop();
        }
        p.restore();
        paintGesture(p);
        // Contour de la forme des outils de peinture, avec + ou −
        const Tool t = dlg_->tool();
        if (brushes(t) && underMouse() && !space_ && !panning_) {
            const double r = (resizing_ ? dlg_->brushSize() : dlg_->brushSize()) / 2 * scale_;
            const QPointF c = resizing_ ? resizeAt_ : mouse_;
            p.setRenderHint(QPainter::Antialiasing);
            for (const auto& [color, width] : {std::pair{QColor(0, 0, 0, 160), 3.0}, std::pair{QColor(255, 255, 255, 230), 1.0}}) {
                p.setPen(QPen(color, width));
                p.setBrush(Qt::NoBrush);
                p.drawEllipse(c, r, r);
                if (!resizing_) {
                    const bool add = dlg_->addMode() != bool(QApplication::keyboardModifiers() & Qt::AltModifier);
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
        p.setRenderHint(QPainter::Antialiasing);
        const auto antsLine = [&](const QPolygonF& line, bool closed) {
            for (const QPen& pen : {QPen(Qt::black, 1), QPen(Qt::white, 1, Qt::DashLine)}) {
                p.setPen(pen);
                p.setBrush(Qt::NoBrush);
                if (closed) p.drawPolygon(line);
                else p.drawPolyline(line);
            }
        };
        if (const auto& g = dlg_->gesture()) {
            QPolygonF line;
            for (const QPointF& pt : g->points) line << toView(pt);
            if (brushes(g->tool)) {
                // Le trait d'un bord à l'autre de la pointe, d'une seule teinte, tant que le geste est ouvert
                p.setPen(QPen(g->add ? QColor(255, 255, 255, 70) : QColor(0, 0, 0, 70), dlg_->brushSize() * scale_, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                p.setBrush(Qt::NoBrush);
                if (line.size() == 1) p.drawPoint(line.front());
                else p.drawPolyline(line);
            } else if (g->tool == Tool::Object && g->points.size() >= 2) {
                antsLine(QPolygonF(QRectF(line.front(), line.back()).normalized()), true);
            } else if (g->tool == Tool::Lasso) {
                antsLine(line, false);
            }
        }
        if (dlg_->polygonOpen()) {
            QPolygonF line;
            for (const QPointF& pt : dlg_->polygon()) line << toView(pt);
            line << mouse_;
            antsLine(line, false);
        }
        p.restore();
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        mouse_ = e->position();
        const Tool t = dlg_->tool();
        const Qt::KeyboardModifiers m = e->modifiers();
        // Redimensionner la forme : Alt + glisser du bouton droit, ou Ctrl + Alt + glisser
        if (brushes(t) && ((e->button() == Qt::RightButton && (m & Qt::AltModifier)) ||
                           (e->button() == Qt::LeftButton && (m & Qt::AltModifier) && (m & Qt::ControlModifier)))) {
            resizing_ = true;
            resizeAt_ = e->position();
            resizeSize_ = dlg_->brushSize();
            resizeHardness_ = dlg_->hardness();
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
        dlg_->press(toDoc(e->position()), m & Qt::AltModifier, m & Qt::ShiftModifier, 1, scale_);
        update();
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton && dlg_->tool() == Tool::PolygonalLasso && !space_) {
            dlg_->press(toDoc(e->position()), e->modifiers() & Qt::AltModifier, e->modifiers() & Qt::ShiftModifier, 2, scale_);
            update();
            return;
        }
        mousePressEvent(e);
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        mouse_ = e->position();
        if (resizing_) {
            // Vers la droite : plus grand ; vers le bas : plus dur (Pinceau)
            const QPointF d = e->position() - resizeAt_;
            dlg_->setBrushSize(std::clamp(resizeSize_ + 2 * d.x() / scale_, 1.0, 5000.0));
            if (dlg_->tool() == Tool::Brush) dlg_->setHardnessFromResize(std::clamp(resizeHardness_ + d.y() / 2, 0.0, 100.0));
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
        dlg_->move(toDoc(e->position()), e->modifiers() & Qt::ShiftModifier, scale_);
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
        dlg_->release(toDoc(e->position()), scale_);
        update();
    }
    void wheelEvent(QWheelEvent* e) override
    {
        // Comme sur l'image : Alt zoome, ou la molette seule avec « Zoom avec la molette de défilement » (PhotoCraft #21311)
        QPointF pan;
        if (const double factor = fullwindow::wheel(e, wheelZooms_, pan); factor != 1) {
            zoomAt(e->position(), factor);
        } else {
            origin_ += pan / 2;
            fitted_ = false;
            update();
        }
    }
    void enterEvent(QEnterEvent* e) override
    {
        mouse_ = e->position(); // une boîte ouverte sous le pointeur : le contour est déjà à sa place
        update();
    }
    void leaveEvent(QEvent*) override { update(); }

private:
    SelectMaskDialog* dlg_;
    double scale_ = 1;
    QPointF origin_;
    QTimer antsTimer_; // tant que la vue montre des tracés de sélection
    int antsPhase_ = 0;
    bool fitted_ = true, first_ = true, space_ = false, panning_ = false, resizing_ = false;
    const bool wheelZooms_ = Preferences::load().wheelZooms;
    QPointF panFrom_, mouse_, resizeAt_;
    double resizeSize_ = 30, resizeHardness_ = 100;
};

// Un seul calcul à la fois par boîte. Le travailleur ne connaît ni la session ni les widgets.
// La copie du document partage ses tuiles en lecture et reste valable si la boîte se ferme.
struct SelectMaskDialog::PreviewWorker {
    PreviewWorker(const img::Document& doc, img::Mask start) : source(doc), start_(std::move(start)), cachedBase(start_) {}

    img::Document source;
    img::Mask start_;
    img::Document proxy;
    int proxyK = 0;
    std::vector<img::SelectionEdit> cachedEdits;
    img::Mask cachedBase;

    State state;
    std::optional<img::SelectionEdit> liveEdit;
    int k = 1;
    View view = View::OnionSkin;
    bool sampleAll = false, showEdge = false, showOriginal = false, hideView = false, indicatesSelected = false;
    double opacity = 1;
    QColor overlayColor;

    QImage image;
    img::Mask coverage;
    std::vector<img::Edge> ants;

    img::Mask baseFor();
    void render(const QPromise<void>& job);
};

// --- Boîte ---

QString SelectMaskDialog::tr(const char* text) { return QCoreApplication::translate("SelectMaskDialog", text); }

SelectMaskDialog* currentSelectMaskDialog() { return gCurrent; }

SelectMaskDialog::SelectMaskDialog(QWidget* parent, Session* session, bool targetMask) : QDialog(parent), targetMask_(targetMask)
{
    gCurrent = this;
    setObjectName(QStringLiteral("selectMaskDialog"));
    new UndoKeys(this, [this](bool back) { // par keyPressEvent, où une touche donnée à l'espace passe avant
        QKeyEvent key(QEvent::KeyPress, Qt::Key_Z, back ? Qt::KeyboardModifiers(Qt::ControlModifier) : Qt::ControlModifier | Qt::ShiftModifier);
        keyPressEvent(&key);
    });
    const img::Document& doc = session->doc();
    w_ = doc.width();
    h_ = doc.height();
    name_ = session->title();
    worker_ = std::make_shared<PreviewWorker>(doc, session->selectAndMaskStart(targetMask));
    // Masque de fusion seul, ou masque ciblé : la sortie part sur le masque de fusion
    const img::Layer* active = doc.activeLayer();
    const bool maskOnly = !doc.hasSelection() && active && active->mask;
    if (maskOnly || targetMask) state_.refine.output = Output::LayerMask;
    loadSettings();
    history_ = {state_};
    pos_ = 0;
    buildUi();
    syncControls();
    updateTitle(100);
    resize(1280, 820);
    schedule();
}

SelectMaskDialog::~SelectMaskDialog()
{
    if (watcher_) watcher_->cancel();
    gCurrent = nullptr;
}

void SelectMaskDialog::updateTitle(double zoomPercent)
{
    setWindowTitle(tr("Sélectionner et masquer (%1, %2 %)").arg(name_, QLocale().toString(zoomPercent, 'f', zoomPercent < 10 ? 1 : 0)));
}

void SelectMaskDialog::loadSettings()
{
    QSettings st;
    st.beginGroup(QStringLiteral("selectAndMask"));
    // Les paramètres mémorisés ne valent que si Mémoriser les paramètres était coché
    remember_ = st.value(QStringLiteral("remember"), false).toBool();
    if (remember_) {
        const QString v = st.value(QStringLiteral("view")).toString();
        for (int i = 0; i < 7; ++i)
            if (v == QLatin1String(kViews[i].id)) view_ = static_cast<View>(i);
        const QStringList ops = st.value(QStringLiteral("opacities")).toStringList();
        for (int i = 0; i < 7 && i < ops.size(); ++i) opacities_[static_cast<size_t>(i)] = std::clamp(ops[i].toDouble(), 0.0, 100.0);
        showEdge_ = st.value(QStringLiteral("showEdge"), false).toBool();
        showOriginal_ = st.value(QStringLiteral("showOriginal"), false).toBool();
        overlayColor_ = QColor(st.value(QStringLiteral("overlayColor"), QStringLiteral("#ff0000")).toString());
        indicatesSelected_ = st.value(QStringLiteral("indicatesSelected"), false).toBool();
        realTime_ = st.value(QStringLiteral("realTime"), true).toBool();
        highQuality_ = st.value(QStringLiteral("highQuality"), false).toBool();
        Refine& r = state_.refine;
        r.radius = std::clamp(st.value(QStringLiteral("radius"), 0).toDouble(), 0.0, 250.0);
        r.smartRadius = st.value(QStringLiteral("smartRadius"), false).toBool();
        r.smooth = std::clamp(st.value(QStringLiteral("smooth"), 0).toDouble(), 0.0, 100.0);
        r.feather = std::clamp(st.value(QStringLiteral("feather"), 0).toDouble(), 0.0, 1000.0);
        r.contrast = std::clamp(st.value(QStringLiteral("contrast"), 0).toDouble(), 0.0, 100.0);
        r.shiftEdge = std::clamp(st.value(QStringLiteral("shiftEdge"), 0).toDouble(), -100.0, 100.0);
        r.decontaminate = st.value(QStringLiteral("decontaminate"), false).toBool();
        r.amount = std::clamp(st.value(QStringLiteral("amount"), 100).toDouble(), 0.0, 100.0);
        const QString o = st.value(QStringLiteral("output")).toString();
        for (const OutputDef& d : kOutputs)
            if (o == QLatin1String(d.id)) r.output = d.output;
        if (!allowed(r.output, r.decontaminate)) r.output = Output::NewLayerWithMask;
    }
}

void SelectMaskDialog::saveSettings()
{
    QSettings st;
    st.beginGroup(QStringLiteral("selectAndMask"));
    st.remove(QString());
    st.setValue(QStringLiteral("remember"), remember_);
    if (!remember_) return;
    st.setValue(QStringLiteral("view"), QString::fromLatin1(kViews[static_cast<int>(view_)].id));
    QStringList ops;
    for (const double o : opacities_) ops << QString::number(o);
    st.setValue(QStringLiteral("opacities"), ops);
    st.setValue(QStringLiteral("showEdge"), showEdge_);
    st.setValue(QStringLiteral("showOriginal"), showOriginal_);
    st.setValue(QStringLiteral("overlayColor"), overlayColor_.name());
    st.setValue(QStringLiteral("indicatesSelected"), indicatesSelected_);
    st.setValue(QStringLiteral("realTime"), realTime_);
    st.setValue(QStringLiteral("highQuality"), highQuality_);
    const Refine& r = state_.refine;
    st.setValue(QStringLiteral("radius"), r.radius);
    st.setValue(QStringLiteral("smartRadius"), r.smartRadius);
    st.setValue(QStringLiteral("smooth"), r.smooth);
    st.setValue(QStringLiteral("feather"), r.feather);
    st.setValue(QStringLiteral("contrast"), r.contrast);
    st.setValue(QStringLiteral("shiftEdge"), r.shiftEdge);
    st.setValue(QStringLiteral("decontaminate"), r.decontaminate);
    st.setValue(QStringLiteral("amount"), r.amount);
    for (const OutputDef& d : kOutputs)
        if (d.output == r.output) st.setValue(QStringLiteral("output"), QString::fromLatin1(d.id));
}

void SelectMaskDialog::buildUi()
{
    // Barre d'options : + et −, Taille, Dureté, Échantillonner tous les calques, Sélectionner un sujet, Améliorer les cheveux
    auto* bar = new QHBoxLayout;
    bar->setSpacing(6);
    addButton_ = new QToolButton;
    addButton_->setObjectName(QStringLiteral("selectMaskAdd"));
    addButton_->setIcon(icons::get(QStringLiteral("plus")));
    addButton_->setToolTip(tr("Ajouter à la sélection"));
    subtractButton_ = new QToolButton;
    subtractButton_->setObjectName(QStringLiteral("selectMaskSubtract"));
    subtractButton_->setIcon(icons::get(QStringLiteral("minus")));
    subtractButton_->setToolTip(tr("Soustraire de la sélection"));
    for (QToolButton* b : {addButton_, subtractButton_}) {
        b->setCheckable(true);
        b->setAutoRaise(true);
        bar->addWidget(b);
    }
    connect(addButton_, &QToolButton::clicked, this, [this] { setAddMode(true); });
    connect(subtractButton_, &QToolButton::clicked, this, [this] { setAddMode(false); });
    sizeBox_ = new QWidget;
    {
        auto* l = new QHBoxLayout(sizeBox_);
        l->setContentsMargins(0, 0, 0, 0);
        l->addWidget(new QLabel(tr("Taille :")));
        size_ = new QSpinBox;
        size_->setObjectName(QStringLiteral("selectMaskSize"));
        size_->setRange(1, 5000);
        size_->setSuffix(tr(" px"));
        l->addWidget(size_);
        connect(size_, &QSpinBox::valueChanged, this, [this](int v) {
            if (syncing_ || !brushes(tool_)) return;
            sizes_[static_cast<size_t>(sizeIndex(tool_))] = v;
            if (view_w_) view_w_->update();
        });
    }
    bar->addWidget(sizeBox_);
    hardnessBox_ = new QWidget;
    {
        auto* l = new QHBoxLayout(hardnessBox_);
        l->setContentsMargins(0, 0, 0, 0);
        l->addWidget(new QLabel(tr("Dureté :")));
        hardnessSpin_ = new QSpinBox;
        hardnessSpin_->setObjectName(QStringLiteral("selectMaskHardness"));
        hardnessSpin_->setRange(0, 100);
        hardnessSpin_->setSuffix(tr(" %"));
        l->addWidget(hardnessSpin_);
        connect(hardnessSpin_, &QSpinBox::valueChanged, this, [this](int v) {
            if (!syncing_) hardness_ = v;
        });
    }
    bar->addWidget(hardnessBox_);
    sampleAllBox_ = new QCheckBox(tr("Échantillonner tous les calques"));
    sampleAllBox_->setObjectName(QStringLiteral("selectMaskSampleAll"));
    connect(sampleAllBox_, &QCheckBox::toggled, this, [this](bool on) {
        if (syncing_) return;
        sampleAll_ = on;
        schedule();
    });
    bar->addWidget(sampleAllBox_);
    subjectButton_ = new QPushButton(tr("Sélectionner un sujet"));
    subjectButton_->setObjectName(QStringLiteral("selectMaskSubject"));
    subjectButton_->setAutoDefault(false);
    connect(subjectButton_, &QPushButton::clicked, this, [this] { selectSubject(); });
    bar->addWidget(subjectButton_);
    // Améliorer les cheveux : il faut reconnaître les cheveux ; présent et grisé, comme dans PhotoCraft
    hairButton_ = new QPushButton(tr("Améliorer les cheveux"));
    hairButton_->setObjectName(QStringLiteral("selectMaskRefineHair"));
    hairButton_->setEnabled(false);
    hairButton_->setToolTip(tr("Améliorer les cheveux demande la détection des cheveux, pas encore disponible"));
    hairButton_->setAutoDefault(false);
    bar->addWidget(hairButton_);
    bar->addStretch();

    // Colonne des outils
    auto* strip = new QVBoxLayout;
    strip->setSpacing(2);
    const std::array<std::vector<Tool>, 6> groups{{{Tool::Quick, Tool::Object},
                                                   {Tool::RefineEdge},
                                                   {Tool::Brush},
                                                   {Tool::Lasso, Tool::PolygonalLasso},
                                                   {Tool::Hand},
                                                   {Tool::Zoom}}};
    for (size_t s = 0; s < groups.size(); ++s) {
        auto* b = new QToolButton;
        b->setObjectName(QStringLiteral("selectMaskSlot%1").arg(s));
        b->setIconSize(QSize(18, 18));
        b->setCheckable(true);
        b->setAutoRaise(true);
        if (groups[s].size() > 1) {
            auto* menu = new QMenu(b);
            for (const Tool t : groups[s]) {
                const ToolDef& d = toolDef(t);
                QAction* a = menu->addAction(icons::get(QString::fromLatin1(d.icon)), keys_.shown(d.command).isEmpty() ? tr(d.name) : QStringLiteral("%1\t%2").arg(tr(d.name), keys_.shown(d.command)));
                a->setObjectName(QString::fromLatin1(d.object));
                connect(a, &QAction::triggered, this, [this, t] { setTool(t); });
            }
            b->setMenu(menu);
            b->setPopupMode(QToolButton::DelayedPopup);
        }
        const Tool first = groups[s].front();
        connect(b, &QToolButton::clicked, this, [this, s, first] {
            // Le bouton reprend l'outil montré de son groupe
            setTool(s == 0 ? lastW_ : s == 3 ? lastL_ : first);
        });
        slots_[s] = b;
        strip->addWidget(b);
        if (s == 3) strip->addSpacing(8);
    }
    strip->addStretch();

    view_w_ = new SelectMaskView(this);

    // Panneau Propriétés
    auto* props = new QWidget;
    props->setObjectName(QStringLiteral("selectMaskProperties"));
    auto* pv = new QVBoxLayout(props);
    pv->setContentsMargins(6, 0, 6, 0);
    rememberBox_ = new QCheckBox(tr("Mémoriser les paramètres"));
    rememberBox_->setObjectName(QStringLiteral("selectMaskRemember"));
    connect(rememberBox_, &QCheckBox::toggled, this, [this](bool on) { remember_ = on; });
    pv->addWidget(rememberBox_);

    const auto sliderRow = [this](QFormLayout* f, const QString& label, const char* object, double min, double max, int decimals, const QString& suffix) {
        SliderRow row;
        row.scale = std::pow(10.0, decimals);
        row.slider = new QSlider(Qt::Horizontal);
        row.slider->setObjectName(QStringLiteral("%1Slider").arg(QLatin1String(object)));
        row.slider->setRange(static_cast<int>(std::lround(min * row.scale)), static_cast<int>(std::lround(max * row.scale)));
        row.spin = new QDoubleSpinBox;
        row.spin->setObjectName(QLatin1String(object));
        row.spin->setRange(min, max);
        row.spin->setDecimals(decimals);
        row.spin->setSuffix(suffix);
        row.spin->setKeyboardTracking(false);
        auto* w = new QWidget;
        auto* l = new QHBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        l->addWidget(row.slider, 1);
        l->addWidget(row.spin);
        f->addRow(label, w);
        const SliderRow r = row;
        connect(row.slider, &QSlider::valueChanged, this, [this, r](int v) {
            if (syncing_) return;
            syncing_ = true;
            r.spin->setValue(v / r.scale);
            syncing_ = false;
            refineEdited(!dragging_);
        });
        connect(row.slider, &QSlider::sliderPressed, this, [this] { dragging_ = true; });
        connect(row.slider, &QSlider::sliderReleased, this, [this] {
            dragging_ = false;
            settle();
        });
        connect(row.spin, &QDoubleSpinBox::valueChanged, this, [this, r](double v) {
            if (syncing_) return;
            syncing_ = true;
            r.slider->setValue(static_cast<int>(std::lround(v * r.scale)));
            syncing_ = false;
            refineEdited(true);
        });
        return row;
    };

    {
        auto* g = new QGroupBox(tr("Mode d'affichage"));
        g->setObjectName(QStringLiteral("selectMaskViewMode"));
        auto* f = new QFormLayout(g);
        viewForm_ = f;
        viewCombo_ = new QComboBox;
        viewCombo_->setObjectName(QStringLiteral("selectMaskViewCombo"));
        for (const ViewDef& v : kViews) viewCombo_->addItem(keys_.caption(tr(v.name), v.command));
        connect(viewCombo_, &QComboBox::currentIndexChanged, this, [this](int i) {
            if (!syncing_ && i >= 0) setView(static_cast<View>(i));
        });
        f->addRow(tr("Affichage :"), viewCombo_);
        opacityRow_ = new QWidget;
        {
            auto* l = new QHBoxLayout(opacityRow_);
            l->setContentsMargins(0, 0, 0, 0);
            l->addWidget(new QLabel(tr("Opacité :")));
            opacitySlider_ = new QSlider(Qt::Horizontal);
            opacitySlider_->setObjectName(QStringLiteral("selectMaskOpacitySlider"));
            opacitySlider_->setRange(0, 100);
            opacitySpin_ = new QSpinBox;
            opacitySpin_->setObjectName(QStringLiteral("selectMaskOpacity"));
            opacitySpin_->setRange(0, 100);
            opacitySpin_->setSuffix(tr(" %"));
            l->addWidget(opacitySlider_, 1);
            l->addWidget(opacitySpin_);
            const auto set = [this](int v) {
                if (syncing_) return;
                opacities_[static_cast<size_t>(view_)] = v;
                syncViewControls();
                schedule();
            };
            connect(opacitySlider_, &QSlider::valueChanged, this, set);
            connect(opacitySpin_, &QSpinBox::valueChanged, this, set);
        }
        f->addRow(opacityRow_);
        showEdgeBox_ = new QCheckBox(keys_.caption(tr("Afficher le contour"), "maskView.show_edge"));
        showEdgeBox_->setObjectName(QStringLiteral("selectMaskShowEdge"));
        showOriginalBox_ = new QCheckBox(keys_.caption(tr("Afficher l'original"), "maskView.show_original"));
        showOriginalBox_->setObjectName(QStringLiteral("selectMaskShowOriginal"));
        connect(showEdgeBox_, &QCheckBox::toggled, this, [this](bool on) {
            if (syncing_) return;
            showEdge_ = on;
            schedule();
        });
        connect(showOriginalBox_, &QCheckBox::toggled, this, [this](bool on) {
            if (syncing_) return;
            showOriginal_ = on;
            schedule();
        });
        f->addRow(showEdgeBox_);
        f->addRow(showOriginalBox_);
        auto* hint = new QLabel(tr("%1 fait défiler les affichages ; maintenez %2 pour voir l'image").arg(keys_.shown("maskView.next_view"), keys_.shown("maskView.hide_view")));
        if (keys_.shown("maskView.next_view").isEmpty() || keys_.shown("maskView.hide_view").isEmpty()) hint->hide();
        hint->setWordWrap(true);
        hint->setEnabled(false);
        f->addRow(hint);
        realTimeBox_ = new QCheckBox(tr("Affinage en temps réel"));
        realTimeBox_->setObjectName(QStringLiteral("selectMaskRealTime"));
        connect(realTimeBox_, &QCheckBox::toggled, this, [this](bool on) {
            if (!syncing_) realTime_ = on;
        });
        highQualityBox_ = new QCheckBox(tr("Aperçu haute qualité"));
        highQualityBox_->setObjectName(QStringLiteral("selectMaskHighQuality"));
        connect(highQualityBox_, &QCheckBox::toggled, this, [this](bool on) {
            if (syncing_) return;
            highQuality_ = on;
            schedule();
        });
        f->addRow(realTimeBox_);
        f->addRow(highQualityBox_);
        // Incrustation : Couleur et Indique
        overlayRows_ = new QWidget;
        {
            auto* of = new QFormLayout(overlayRows_);
            of->setContentsMargins(0, 0, 0, 0);
            colorButton_ = new QPushButton;
            colorButton_->setObjectName(QStringLiteral("selectMaskOverlayColor"));
            colorButton_->setAutoDefault(false);
            colorButton_->setFixedSize(40, 20);
            connect(colorButton_, &QPushButton::clicked, this, [this] {
                const auto show = [this](const QColor& c) { // PhotoCraft #9886
                    overlayColor_ = c;
                    syncViewControls();
                    schedule();
                };
                if (const QColor c = ColorPickerDialog::getColor(overlayColor_, this, tr("Couleur"), show); c.isValid()) show(c);
            });
            of->addRow(tr("Couleur :"), colorButton_);
            indicates_ = new QComboBox;
            indicates_->setObjectName(QStringLiteral("selectMaskIndicates"));
            indicates_->addItems({tr("Zones masquées"), tr("Zones sélectionnées")});
            connect(indicates_, &QComboBox::currentIndexChanged, this, [this](int i) {
                if (syncing_) return;
                indicatesSelected_ = i == 1;
                schedule();
            });
            of->addRow(tr("Indique :"), indicates_);
        }
        f->addRow(overlayRows_);
        pv->addWidget(g);
    }
    {
        auto* g = new QGroupBox(tr("Mode d'affinage"));
        auto* l = new QHBoxLayout(g);
        // Sensible aux couleurs est le seul mode : le choisir ne change rien
        auto* color = new QPushButton(tr("Sensible aux couleurs"));
        color->setObjectName(QStringLiteral("selectMaskColorAware"));
        color->setCheckable(true);
        color->setChecked(true);
        color->setAutoDefault(false);
        connect(color, &QPushButton::clicked, color, [color] { color->setChecked(true); });
        auto* object = new QPushButton(tr("Sensible aux objets"));
        object->setObjectName(QStringLiteral("selectMaskObjectAware"));
        object->setCheckable(true);
        object->setEnabled(false);
        object->setAutoDefault(false);
        object->setToolTip(tr("Sensible aux objets demande un modèle de segmentation, pas encore disponible"));
        l->addWidget(color);
        l->addWidget(object);
        pv->addWidget(g);
    }
    {
        auto* g = new QGroupBox(tr("Détection des contours"));
        auto* f = new QFormLayout(g);
        radius_ = sliderRow(f, tr("Rayon :"), "selectMaskRadius", 0, 250, 0, tr(" px"));
        smartRadius_ = new QCheckBox(tr("Rayon dynamique"));
        smartRadius_->setObjectName(QStringLiteral("selectMaskSmartRadius"));
        connect(smartRadius_, &QCheckBox::toggled, this, [this] { refineEdited(true); });
        f->addRow(smartRadius_);
        pv->addWidget(g);
    }
    {
        auto* g = new QGroupBox(tr("Améliorations globales"));
        auto* f = new QFormLayout(g);
        smooth_ = sliderRow(f, tr("Lisser :"), "selectMaskSmooth", 0, 100, 0, QString());
        feather_ = sliderRow(f, tr("Contour progressif :"), "selectMaskFeather", 0, 1000, 1, tr(" px"));
        contrast_ = sliderRow(f, tr("Contraste :"), "selectMaskContrast", 0, 100, 0, tr(" %"));
        shift_ = sliderRow(f, tr("Décaler le contour :"), "selectMaskShiftEdge", -100, 100, 0, tr(" %"));
        auto* row = new QHBoxLayout;
        auto* clear = new QPushButton(tr("Effacer la sélection"));
        clear->setObjectName(QStringLiteral("selectMaskClear"));
        auto* inv = new QPushButton(tr("Inverser"));
        inv->setObjectName(QStringLiteral("selectMaskInvert"));
        for (QPushButton* b : {clear, inv}) {
            b->setAutoDefault(false);
            row->addWidget(b);
        }
        connect(clear, &QPushButton::clicked, this, [this] { clearSelection(); });
        connect(inv, &QPushButton::clicked, this, [this] { invert(); });
        f->addRow(row);
        pv->addWidget(g);
    }
    {
        auto* g = new QGroupBox(tr("Paramètres de sortie"));
        auto* f = new QFormLayout(g);
        decontaminate_ = new QCheckBox(tr("Décontaminer les couleurs"));
        decontaminate_->setObjectName(QStringLiteral("selectMaskDecontaminate"));
        connect(decontaminate_, &QCheckBox::toggled, this, [this] { refineEdited(true); });
        f->addRow(decontaminate_);
        amount_ = sliderRow(f, tr("Quantité :"), "selectMaskAmount", 0, 100, 0, tr(" %"));
        output_ = new QComboBox;
        output_->setObjectName(QStringLiteral("selectMaskOutput"));
        connect(output_, &QComboBox::currentIndexChanged, this, [this] { refineEdited(true); });
        f->addRow(tr("Sortie vers :"), output_);
        pv->addWidget(g);
    }
    error_ = new QLabel;
    error_->setObjectName(QStringLiteral("selectMaskError"));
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

    // Pied : Réinitialiser à gauche, OK et Annuler
    auto* resetButton = new QToolButton;
    resetButton->setObjectName(QStringLiteral("selectMaskReset"));
    resetButton->setIcon(icons::get(QStringLiteral("undo-2")));
    resetButton->setToolTip(tr("Réinitialiser"));
    resetButton->setAutoRaise(true);
    connect(resetButton, &QToolButton::clicked, this, [this] { reset(); });
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* bottom = new QHBoxLayout;
    bottom->addWidget(resetButton);
    bottom->addStretch();
    bottom->addWidget(box);

    auto* right = new QVBoxLayout;
    right->addWidget(scroll, 1);
    right->addLayout(bottom);
    auto* middle = new QHBoxLayout;
    middle->addLayout(strip);
    middle->addWidget(view_w_, 1);
    middle->addLayout(right);
    auto* main = new QVBoxLayout(this);
    main->addLayout(bar);
    main->addLayout(middle, 1);
    view_w_->setFocus();

    connect(this, &QDialog::accepted, this, [this] { saveSettings(); });
}

void SelectMaskDialog::syncToolControls()
{
    syncing_ = true;
    for (size_t s = 0; s < slots_.size(); ++s) {
        const Tool shown = s == 0 ? lastW_ : s == 3 ? lastL_ : s == 1 ? Tool::RefineEdge : s == 2 ? Tool::Brush : s == 4 ? Tool::Hand : Tool::Zoom;
        const ToolDef& d = toolDef(shown);
        slots_[s]->setIcon(icons::get(QString::fromLatin1(d.icon)));
        slots_[s]->setToolTip(keys_.caption(tr(d.name), d.command));
        slots_[s]->setChecked(static_cast<int>(s) == slotOf(tool_));
    }
    const bool e = edits(tool_);
    addButton_->setVisible(e);
    subtractButton_->setVisible(e);
    addButton_->setChecked(add_);
    subtractButton_->setChecked(!add_);
    sizeBox_->setVisible(brushes(tool_));
    size_->setValue(static_cast<int>(std::lround(brushSize())));
    hardnessBox_->setVisible(tool_ == Tool::Brush);
    hardnessSpin_->setValue(static_cast<int>(std::lround(hardness_)));
    sampleAllBox_->setVisible(tool_ == Tool::Quick || tool_ == Tool::RefineEdge || tool_ == Tool::Object);
    sampleAllBox_->setChecked(sampleAll_);
    subjectButton_->setVisible(e);
    hairButton_->setVisible(e);
    syncing_ = false;
    if (view_w_) view_w_->updateCursor();
}

void SelectMaskDialog::syncViewControls()
{
    syncing_ = true;
    viewCombo_->setCurrentIndex(static_cast<int>(view_));
    const bool hasOpacity = kViews[static_cast<int>(view_)].opacity;
    viewForm_->setRowVisible(opacityRow_, hasOpacity);
    const int o = static_cast<int>(std::lround(opacities_[static_cast<size_t>(view_)]));
    opacitySlider_->setValue(o);
    opacitySpin_->setValue(o);
    showEdgeBox_->setChecked(showEdge_);
    showOriginalBox_->setChecked(showOriginal_);
    realTimeBox_->setChecked(realTime_);
    highQualityBox_->setChecked(highQuality_);
    viewForm_->setRowVisible(overlayRows_, view_ == View::Overlay);
    colorButton_->setStyleSheet(QStringLiteral("background: %1; border: 1px solid #888;").arg(overlayColor_.name()));
    indicates_->setCurrentIndex(indicatesSelected_ ? 1 : 0);
    rememberBox_->setChecked(remember_);
    syncing_ = false;
}

void SelectMaskDialog::fillOutputs()
{
    const bool was = syncing_;
    syncing_ = true;
    output_->clear();
    for (const OutputDef& d : kOutputs) {
        if (!allowed(d.output, state_.refine.decontaminate)) continue;
        output_->addItem(tr(d.name), static_cast<int>(d.output));
        if (d.output == state_.refine.output) output_->setCurrentIndex(output_->count() - 1);
    }
    syncing_ = was;
}

void SelectMaskDialog::syncControls()
{
    syncing_ = true;
    const Refine& r = state_.refine;
    const auto set = [](const SliderRow& row, double v) {
        row.spin->setValue(v);
        row.slider->setValue(static_cast<int>(std::lround(v * row.scale)));
    };
    set(radius_, r.radius);
    set(smooth_, r.smooth);
    set(feather_, r.feather);
    set(contrast_, r.contrast);
    set(shift_, r.shiftEdge);
    set(amount_, r.amount);
    smartRadius_->setChecked(r.smartRadius);
    decontaminate_->setChecked(r.decontaminate);
    amount_.slider->setEnabled(r.decontaminate);
    amount_.spin->setEnabled(r.decontaminate);
    fillOutputs();
    syncing_ = false;
    syncToolControls();
    syncViewControls();
}

void SelectMaskDialog::refineEdited(bool settleNow)
{
    if (syncing_) return;
    Refine r = state_.refine;
    r.radius = radius_.spin->value();
    r.smooth = smooth_.spin->value();
    r.feather = feather_.spin->value();
    r.contrast = contrast_.spin->value();
    r.shiftEdge = shift_.spin->value();
    r.amount = amount_.spin->value();
    r.smartRadius = smartRadius_->isChecked();
    const bool turnedOn = decontaminate_->isChecked() && !r.decontaminate;
    r.decontaminate = decontaminate_->isChecked();
    if (output_->currentIndex() >= 0) r.output = static_cast<Output>(output_->currentData().toInt());
    // Décontaminer les couleurs fait passer Sortie vers de Sélection ou Masque de fusion à Nouveau calque avec masque
    if (turnedOn && !allowed(r.output, true)) r.output = Output::NewLayerWithMask;
    state_.refine = r;
    syncing_ = true;
    amount_.slider->setEnabled(r.decontaminate);
    amount_.spin->setEnabled(r.decontaminate);
    syncing_ = false;
    fillOutputs();
    if (settleNow) settle();
    schedule();
}

void SelectMaskDialog::settle()
{
    if (history_[pos_] == state_) return;
    history_.resize(pos_ + 1);
    history_.push_back(state_);
    pos_ = history_.size() - 1;
}

void SelectMaskDialog::undo()
{
    cancelGesture();
    dropPolygon();
    settle();
    if (pos_ == 0) return;
    state_ = history_[--pos_];
    setError({});
    syncControls();
    schedule();
}

void SelectMaskDialog::redo()
{
    cancelGesture();
    dropPolygon();
    if (pos_ + 1 >= history_.size()) return;
    state_ = history_[++pos_];
    setError({});
    syncControls();
    schedule();
}

void SelectMaskDialog::reset()
{
    cancelGesture();
    dropPolygon();
    state_ = State{};
    setError({});
    settle();
    syncControls();
    schedule();
}

void SelectMaskDialog::setError(const QString& text)
{
    error_->setText(text);
    error_->setVisible(!text.isEmpty());
}

QString SelectMaskDialog::errorText() const { return error_->text(); }

bool SelectMaskDialog::addEdit(img::SelectionEdit e)
{
    const QLocale loc;
    if (state_.edits.size() >= kMaxEdits) {
        setError(tr("au plus %1 retouches : annulez-en quelques-unes, ou réinitialisez").arg(loc.toString(qulonglong(kMaxEdits))));
        return false;
    }
    size_t held = 0;
    for (const img::SelectionEdit& x : state_.edits) held += x.tool == img::SelectionEdit::Tool::Object ? 0 : x.points.size();
    if (held + (e.tool == img::SelectionEdit::Tool::Object ? 0 : e.points.size()) > kMaxEditPoints) {
        setError(tr("au plus %1 points dans toutes les retouches : annulez-en quelques-unes, ou réinitialisez").arg(loc.toString(qulonglong(kMaxEditPoints))));
        return false;
    }
    setError({});
    state_.edits.push_back(std::move(e));
    settle();
    schedule();
    return true;
}

bool SelectMaskDialog::addStroke(img::EdgeStroke s)
{
    const QLocale loc;
    if (state_.strokes.size() >= kMaxStrokes) {
        setError(tr("au plus %1 traits du Pinceau Améliorer le contour : annulez-en quelques-uns, ou réinitialisez").arg(loc.toString(qulonglong(kMaxStrokes))));
        return false;
    }
    size_t held = 0;
    for (const img::EdgeStroke& x : state_.strokes) held += x.points.size();
    if (held + s.points.size() > kMaxStrokePoints) {
        setError(tr("au plus %1 points dans tous les traits du Pinceau Améliorer le contour : annulez-en quelques-uns, ou réinitialisez")
                     .arg(loc.toString(qulonglong(kMaxStrokePoints))));
        return false;
    }
    setError({});
    state_.strokes.push_back(std::move(s));
    settle();
    schedule();
    return true;
}

void SelectMaskDialog::selectSubject()
{
    img::SelectionEdit e;
    e.tool = img::SelectionEdit::Tool::Subject;
    e.sampleAllLayers = sampleAll_;
    addEdit(e);
}

void SelectMaskDialog::clearSelection()
{
    img::SelectionEdit e;
    e.tool = img::SelectionEdit::Tool::Clear;
    addEdit(e);
}

void SelectMaskDialog::invert()
{
    img::SelectionEdit e;
    e.tool = img::SelectionEdit::Tool::Invert;
    addEdit(e);
}

void SelectMaskDialog::setTool(Tool t)
{
    if (t != tool_) {
        cancelGesture();
        if (t != Tool::PolygonalLasso) dropPolygon();
    }
    tool_ = t;
    if (slotOf(t) == 0) lastW_ = t;
    if (slotOf(t) == 3) lastL_ = t;
    syncToolControls();
}

void SelectMaskDialog::setView(View v)
{
    view_ = v;
    syncViewControls();
    schedule();
}

void SelectMaskDialog::setAddMode(bool add)
{
    add_ = add;
    syncToolControls();
}

double SelectMaskDialog::brushSize() const { return sizes_[static_cast<size_t>(sizeIndex(tool_))]; }

void SelectMaskDialog::setBrushSize(double v)
{
    if (!brushes(tool_) || !std::isfinite(v)) return;
    sizes_[static_cast<size_t>(sizeIndex(tool_))] = std::clamp(std::round(v), 1.0, 5000.0);
    syncToolControls();
}

void SelectMaskDialog::setHardnessFromResize(double v)
{
    hardness_ = std::clamp(v, 0.0, 100.0);
    syncToolControls();
}

Session::RefineEdgeOptions SelectMaskDialog::options() const
{
    Session::RefineEdgeOptions o;
    o.params = paramsOf(state_.refine);
    o.strokes = state_.strokes;
    o.edits = state_.edits;
    o.decontaminate = state_.refine.decontaminate;
    o.amount = static_cast<float>(state_.refine.amount);
    o.output = state_.refine.output;
    o.sampleAllLayers = sampleAll_;
    o.targetMask = targetMask_;
    return o;
}

// --- Gestes ---

std::optional<img::SelectionEdit> SelectMaskDialog::builtEdit(const Gesture& g, double zoom) const
{
    if (g.points.empty()) return std::nullopt;
    img::SelectionEdit e;
    e.add = g.add;
    switch (g.tool) {
    case Tool::Quick:
        e.tool = img::SelectionEdit::Tool::Quick;
        e.points = toPoints(g.points);
        e.size = static_cast<float>(sizes_[0]);
        e.sampleAllLayers = sampleAll_;
        return e;
    case Tool::Brush:
        e.tool = img::SelectionEdit::Tool::Brush;
        e.points = toPoints(g.points);
        e.size = static_cast<float>(sizes_[2]);
        e.hardness = static_cast<float>(hardness_);
        return e;
    case Tool::Lasso:
    case Tool::PolygonalLasso:
        if (g.points.size() < 3) return std::nullopt;
        e.tool = img::SelectionEdit::Tool::Lasso;
        e.points = toPoints(g.points);
        return e;
    case Tool::Object: {
        e.tool = img::SelectionEdit::Tool::Object;
        e.sampleAllLayers = sampleAll_;
        const QPointF a = g.points.front(), b = g.points.back();
        // Un clic (ou un tracé de moins de 4 points d'écran) : l'objet sous le point ; sinon le rectangle tracé
        if (std::max(std::abs(b.x() - a.x()), std::abs(b.y() - a.y())) * zoom < kClickSlop) {
            e.points = {toPoint(a)};
        } else {
            e.objectRect = true;
            const QRectF r = QRectF(a, b).normalized();
            e.rect = {static_cast<int>(std::lround(r.x())), static_cast<int>(std::lround(r.y())), static_cast<int>(std::lround(r.width())),
                      static_cast<int>(std::lround(r.height()))};
        }
        return e;
    }
    default: return std::nullopt;
    }
}

std::optional<img::EdgeStroke> SelectMaskDialog::builtStroke(const Gesture& g) const
{
    if (g.tool != Tool::RefineEdge || g.points.empty()) return std::nullopt;
    return img::EdgeStroke{toPoints(g.points), static_cast<float>(sizes_[1]), g.add};
}

void SelectMaskDialog::press(QPointF doc, bool alt, bool shift, int clicks, double zoom)
{
    if (!edits(tool_)) return;
    if (tool_ == Tool::PolygonalLasso) {
        polygonMouse_ = doc;
        if (polygon_.empty()) {
            polygonAdd_ = add_ != alt; // Alt au premier clic inverse le mode
            polygon_.push_back(doc);
            return;
        }
        // Maj : le côté à 45 degrés près
        if (shift) {
            const QPointF last = polygon_.back(), d = doc - last;
            const double len = std::hypot(d.x(), d.y()), ang = std::round(std::atan2(d.y(), d.x()) / (std::numbers::pi / 4)) * (std::numbers::pi / 4);
            doc = last + QPointF(std::cos(ang) * len, std::sin(ang) * len);
        }
        const QPointF first = polygon_.front();
        // Un double clic, ou un clic sur le premier sommet, ferme le polygone
        if (clicks >= 2 || (polygon_.size() >= 3 && std::hypot(doc.x() - first.x(), doc.y() - first.y()) * zoom <= kCloseReach)) {
            if (clicks >= 2 && polygon_.back() != doc) polygon_.push_back(doc);
            closePolygon();
            return;
        }
        polygon_.push_back(doc);
        return;
    }
    gesture_ = Gesture{tool_, add_ != alt, {doc}};
    if (realTime_) schedule();
}

void SelectMaskDialog::move(QPointF doc, bool, double)
{
    polygonMouse_ = doc;
    if (!gesture_) return;
    std::vector<QPointF>& pts = gesture_->points;
    if (gesture_->tool == Tool::Object) {
        pts.resize(1);
        pts.push_back(doc);
    } else {
        // Un point rejoint le trait à au moins un huitième de la taille (1 pixel au moins) ; 0,5 pixel au Lasso
        const double step = brushes(gesture_->tool) ? std::max(sizes_[static_cast<size_t>(sizeIndex(gesture_->tool))] / 8, 1.0) : kFreehandStep;
        if (std::hypot(doc.x() - pts.back().x(), doc.y() - pts.back().y()) < step) return;
        pts.push_back(doc);
    }
    if (realTime_) schedule();
}

void SelectMaskDialog::release(QPointF doc, double zoom)
{
    if (!gesture_) return;
    move(doc, false, zoom);
    finishGesture(zoom);
}

void SelectMaskDialog::finishGesture(double zoom)
{
    const Gesture g = *gesture_;
    gesture_.reset();
    if (g.tool == Tool::RefineEdge) {
        if (auto s = builtStroke(g)) addStroke(std::move(*s));
    } else if (auto e = builtEdit(g, zoom)) {
        addEdit(std::move(*e));
    }
    schedule();
}

void SelectMaskDialog::closePolygon()
{
    if (polygon_.empty()) return;
    std::vector<QPointF> pts = std::move(polygon_);
    polygon_.clear();
    if (pts.size() >= 3) {
        img::SelectionEdit e;
        e.tool = img::SelectionEdit::Tool::Lasso;
        e.add = polygonAdd_;
        e.points = toPoints(pts);
        addEdit(std::move(e));
    }
    if (view_w_) view_w_->update();
}

void SelectMaskDialog::dropPolygon()
{
    polygon_.clear();
    if (view_w_) view_w_->update();
}

void SelectMaskDialog::cancelGesture()
{
    if (!gesture_) return;
    gesture_.reset();
    schedule();
}

// --- Touches ---

bool SelectMaskDialog::handleKey(int key, Qt::KeyboardModifiers mods, bool press, bool autoRepeat)
{
    if (!press) {
        if (key == hideKey_ && !autoRepeat && hideView_) {
            hideView_ = false;
            schedule();
            return true;
        }
        if (key == Qt::Key_Space && !autoRepeat) {
            view_w_->setSpace(false);
            return true;
        }
        return false;
    }
    if (polygonOpen()) {
        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            closePolygon();
            return true;
        }
        if (key == Qt::Key_Escape) {
            dropPolygon();
            return true;
        }
        if (key == Qt::Key_Backspace || key == Qt::Key_Delete) {
            polygon_.pop_back();
            view_w_->update();
            return true;
        }
    }
    if (key == Qt::Key_Escape && gesture_) {
        cancelGesture();
        return true;
    }
    if (const QStringList ids = keys_.commands(key, mods); !ids.isEmpty()) {
        runCommand(ids, key, autoRepeat);
        return true;
    }
    if (key == Qt::Key_Space && !autoRepeat) {
        view_w_->setSpace(true);
        return true;
    }
    mods &= ~Qt::KeypadModifier;
    if (mods & Qt::ControlModifier) {
        if (key == Qt::Key_0) {
            view_w_->fit();
            return true;
        }
        if (key == Qt::Key_Plus || key == Qt::Key_Equal) {
            view_w_->zoomAt(QPointF(view_w_->width() / 2.0, view_w_->height() / 2.0), 2);
            return true;
        }
        if (key == Qt::Key_Minus) {
            view_w_->zoomAt(QPointF(view_w_->width() / 2.0, view_w_->height() / 2.0), 0.5);
            return true;
        }
        return false;
    }
    return false;
}

void SelectMaskDialog::runCommand(const QStringList& ids, int key, bool autoRepeat)
{
    // Les outils d'une même touche alternent ; sinon elle reprend le dernier employé d'un groupe
    std::vector<Tool> tools;
    for (const ToolDef& d : kTools)
        if (ids.contains(QLatin1String(d.command))) tools.push_back(d.tool);
    if (!tools.empty()) {
        const auto current = std::ranges::find(tools, tool_);
        if (current != tools.end()) setTool(current + 1 == tools.end() ? tools.front() : *(current + 1));
        else if (std::ranges::find(tools, lastW_) != tools.end()) setTool(lastW_);
        else setTool(std::ranges::find(tools, lastL_) != tools.end() ? lastL_ : tools.front());
        return;
    }
    const QString id = ids.first();
    const bool larger = id == QLatin1String("selectMask.larger");
    if (larger || id == QLatin1String("selectMask.smaller")) {
        // × 0,9 ou × 1,1, d'au moins un pixel
        if (!brushes(tool_)) return;
        const double s = brushSize();
        setBrushSize(larger ? std::max(s * 1.1, s + 1) : std::min(s * 0.9, s - 1));
        view_w_->update();
    } else if (id == QLatin1String("selectMask.toggle_mode")) {
        if (edits(tool_)) setAddMode(!add_);
    } else if (id == QLatin1String("maskView.next_view")) {
        setView(static_cast<View>((static_cast<int>(view_) + 1) % 7));
    } else if (id == QLatin1String("maskView.show_edge") || id == QLatin1String("maskView.show_original")) {
        bool& on = id == QLatin1String("maskView.show_edge") ? showEdge_ : showOriginal_;
        on = !on;
        syncViewControls();
        schedule();
    } else if (id == QLatin1String("maskView.hide_view")) {
        if (autoRepeat || hideView_) return;
        hideView_ = true;
        hideKey_ = key;
        schedule();
    }
    for (int i = 0; i < 7; ++i)
        if (id == QLatin1String(kViews[i].command)) setView(static_cast<View>(i));
}

void SelectMaskDialog::keyPressEvent(QKeyEvent* e)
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
    // Un champ de texte garde ses touches
    if (QWidget* f = focusWidget(); f && (qobject_cast<QAbstractSpinBox*>(f) || qobject_cast<QLineEdit*>(f)) && e->key() != Qt::Key_Escape) {
        QDialog::keyPressEvent(e);
        return;
    }
    if (handleKey(e->key(), e->modifiers(), true, e->isAutoRepeat())) return;
    QDialog::keyPressEvent(e);
}

void SelectMaskDialog::keyReleaseEvent(QKeyEvent* e)
{
    if (handleKey(e->key(), e->modifiers(), false, e->isAutoRepeat())) return;
    QDialog::keyReleaseEvent(e);
}

// --- Aperçu ---

void SelectMaskDialog::schedule()
{
    if (scheduled_) return;
    scheduled_ = true;
    if (watcher_) {
        // Les réglages du dernier geste seront lus à la fin du calcul en cours.
        watcher_->cancel();
        return;
    }
    QTimer::singleShot(0, this, &SelectMaskDialog::startPreview);
}

void SelectMaskDialog::startPreview()
{
    scheduled_ = false;
    auto& w = *worker_;
    w.k = highQuality_ ? 1 : std::max(1, (std::max(w_, h_) + kProxySide - 1) / kProxySide);
    w.state = state_;
    w.view = view_;
    w.opacity = opacities_[static_cast<size_t>(view_)] / 100.0;
    w.sampleAll = sampleAll_;
    w.showEdge = showEdge_;
    w.showOriginal = showOriginal_;
    w.hideView = hideView_;
    w.indicatesSelected = indicatesSelected_;
    w.overlayColor = overlayColor_;
    w.liveEdit.reset();
    if (gesture_ && realTime_) {
        if (gesture_->tool == Tool::RefineEdge) {
            if (auto s = builtStroke(*gesture_)) w.state.strokes.push_back(std::move(*s));
        } else {
            w.liveEdit = builtEdit(*gesture_, view_w_ ? view_w_->scale() : 1.0);
        }
    }

    auto* watcher = new QFutureWatcher<void>(this);
    watcher_ = watcher;
    connect(watcher, &QFutureWatcher<void>::finished, this, [this, watcher] {
        watcher->deleteLater();
        watcher_ = nullptr;
        if (scheduled_) return startPreview(); // un résultat dépassé ne remplace jamais celui affiché
        if (worker_->image.isNull()) return;
        k_ = worker_->k;
        image_ = std::move(worker_->image);
        coverage_ = std::move(worker_->coverage);
        ants_ = std::move(worker_->ants);
        view_w_->update();
    });
    const auto job = std::make_shared<QPromise<void>>();
    job->start();
    watcher->setFuture(job->future());
    QThreadPool::globalInstance()->start(img::withColorSettings([worker = worker_, job] {
        worker->render(*job);
        job->finish();
    }));
}

img::Mask SelectMaskDialog::PreviewWorker::baseFor()
{
    const auto samplerFor = [this](bool all) { return smartSampler(source, all); };
    // Les retouches validées restent en pleine taille, y compris si la qualité de l'aperçu change.
    const auto& done = state.edits;
    if (cachedEdits != done) {
        const bool extends = cachedEdits.size() <= done.size() && std::equal(cachedEdits.begin(), cachedEdits.end(), done.begin());
        const auto first = done.begin() + static_cast<std::ptrdiff_t>(extends ? cachedEdits.size() : 0);
        const std::vector<img::SelectionEdit> rest(first, done.end());
        cachedBase = img::applyEdits(extends ? cachedBase : start_, rest, source.width(), source.height(), samplerFor);
        cachedEdits = done;
    }
    if (!liveEdit) return cachedBase;
    return img::applyEdits(cachedBase, {*liveEdit}, source.width(), source.height(), samplerFor);
}

void SelectMaskDialog::maskPreviewLayers(img::Document& shown, const img::Mask& coverage, View view, double opacity)
{
    const int pw = shown.width(), ph = shown.height();
    // Pelure d'oignon : seul le calque masqué (avec ses groupes et son contenu) reste visible, masqué par
    // c + (1 − c)(1 − o) ; Sur les calques : masqué par c
    const int a = shown.activeOrNone();
    if (a >= 0 && (view == View::OnionSkin || view == View::OnLayers)) {
        if (view == View::OnionSkin) {
            std::vector<bool> keep(static_cast<size_t>(shown.layerCount()), false);
            for (int i = shown.subtreeStart(a); i <= a; ++i) keep[static_cast<size_t>(i)] = true;
            for (int p = shown.parentOf(a); p >= 0; p = shown.parentOf(p)) keep[static_cast<size_t>(p)] = true;
            for (int i = 0; i < shown.layerCount(); ++i)
                if (!keep[static_cast<size_t>(i)]) shown.layer(i).visible = false;
        }
        const double floor = view == View::OnionSkin ? 1 - opacity : 0;
        std::vector<uint8_t> v(static_cast<size_t>(pw) * ph);
        for (int y = 0; y < ph; ++y) {
            uint8_t* row = v.data() + static_cast<size_t>(y) * pw;
            coverage.readRow(y, 0, pw, row);
            for (int x = 0; x < pw; ++x) row[x] = static_cast<uint8_t>(std::lround(row[x] + (255 - row[x]) * floor));
        }
        img::Layer& l = shown.layer(a);
        l.background = false; // l'arrière-plan n'a pas de masque : dans l'aperçu, il en prend un
        l.mask = img::maskFromSelection(img::Mask::fromBytes(pw, ph, v.data(), pw), true);
    }
}

void SelectMaskDialog::PreviewWorker::render(const QPromise<void>& job)
{
    if (job.isCanceled()) return;
    const int pw = (source.width() + k - 1) / k, ph = (source.height() + k - 1) / k;
    if (proxyK != k) {
        proxy = source;
        proxy.clearSelection();
        if (k > 1) img::resizeDocument(proxy, pw, ph, img::Resample::Bilinear);
        proxyK = k;
    }
    if (job.isCanceled()) return;
    img::Document shown = proxy;
    ants.clear();
    coverage = {};
    if (!hideView) {
        const img::Mask sel = img::reduceMask(baseFor(), k);
        if (job.isCanceled()) return;
        const img::Rect canvas{0, 0, pw, ph};
        const Refine& r = state.refine;
        const std::vector<img::EdgeStroke> scaled = scaledStrokes(state.strokes, k);
        if (showEdge) {
            const int radius = static_cast<int>(std::clamp(std::round(r.radius / k), 1.0, 250.0));
            // Rien de sélectionné : OK n'améliore rien, le pinceau ne se montre pas non plus
            const auto brush = sel.bounds().intersected(canvas).empty() ? std::nullopt : img::EdgeBrush::make(scaled, canvas);
            coverage = img::edgeBand(sel, radius, brush ? &*brush : nullptr);
        } else if (showOriginal) {
            coverage = sel;
        } else {
            img::RefineParams p = paramsOf(r);
            p.radius /= static_cast<float>(k);
            p.feather /= static_cast<float>(k);
            const auto brush = img::EdgeBrush::make(scaled, canvas);
            coverage = img::refineMask(smartSampler(proxy, sampleAll), sel, p, brush ? &*brush : nullptr);
        }
        if (job.isCanceled()) return;
        maskPreviewLayers(shown, coverage, view, opacity);
        if (view == View::MarchingAnts) ants = img::outline(coverage);
    }
    if (job.isCanceled()) return;
    image = QImage(pw, ph, QImage::Format_RGBA8888_Premultiplied);
    if (image.isNull()) return;
    shown.composite({0, 0, pw, ph}, image.bits(), image.bytesPerLine());
    if (job.isCanceled()) return;
    // Voiles par-dessus l'image : Incrustation, Sur fond noir, Sur fond blanc, Noir et blanc
    if (!hideView && (view == View::Overlay || view == View::OnBlack || view == View::OnWhite || view == View::BlackAndWhite)) {
        const QColor col = view == View::Overlay ? overlayColor : view == View::OnWhite ? QColor(Qt::white) : QColor(Qt::black);
        std::vector<uint8_t> row(static_cast<size_t>(pw));
        for (int y = 0; y < ph; ++y) {
            coverage.readRow(y, 0, pw, row.data());
            uint8_t* px = image.scanLine(y);
            for (int x = 0; x < pw; ++x, px += 4) {
                const double c = row[static_cast<size_t>(x)] / 255.0;
                if (view == View::BlackAndWhite) {
                    const auto g = static_cast<uint8_t>(std::lround(c * 255));
                    px[0] = px[1] = px[2] = g;
                    px[3] = 255;
                    continue;
                }
                const double m = view == View::Overlay && indicatesSelected ? c : 1 - c;
                const double al = opacity * m;
                const int rgb[3] = {col.red(), col.green(), col.blue()};
                for (int ch = 0; ch < 3; ++ch) px[ch] = static_cast<uint8_t>(std::lround(px[ch] * (1 - al) + rgb[ch] * al));
                px[3] = static_cast<uint8_t>(std::lround(px[3] * (1 - al) + 255 * al));
            }
        }
    }
}

bool runSelectMask(QWidget* parent, Session* session, bool targetMask, Session::RefineEdgeOptions* options)
{
    SelectMaskDialog dlg(parent, session, targetMask);
    if (dlg.exec() != QDialog::Accepted) return false;
    if (options) *options = dlg.options();
    return true;
}
