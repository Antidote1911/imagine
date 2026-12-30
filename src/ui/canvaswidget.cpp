#include "antsbrush.h"
#include "preferences.h"
#include "core/colormanage.h"
#include "core/blendnative.h"
#include "core/geometry.h"
#include "canvaswidget.h"

#include "brushpreview.h"

#include "actionrecorder.h"
#include "rulerline.h"
#include "diagnostics.h"

#include "core/artboard.h"
#include "core/brushcursor.h"
#include "core/frame.h"
#include "core/nativepixels.h"

#include "core/gradientmask.h"
#include "core/heal.h"
#include "core/parallel.h"

#include "blendcombo.h"
#include "imagedialogs.h"
#include "imageio.h"
#include "livepreview.h"
#include "core/selectmodify.h"

#include "glview.h"
#include "icons.h"
#include "paintcursors.h"
#include "theme.h"
#include "valuescrub.h"

#include <bit>

#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QContextMenuEvent>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QKeyEvent>
#include <QPromise>
#include <QScrollBar>
#include <QStackedWidget>
#include <QStyle>
#include <QCheckBox>
#include <QAbstractSpinBox>
#include <QLineEdit>
#include <QMessageBox>
#include <QSettings>
#include <QPushButton>
#include <QMouseEvent>
#include <QGestureEvent>
#include <QtMath>
#include <QNativeGestureEvent>
#include <QApplication>
#include <QPainter>
#include <QRandomGenerator>
#include <QPainterPath>
#include <tuple>
#include <QPolygonF>
#include <QPointingDevice>
#include <QStyleHints>
#include <QTabletEvent>
#include <QThreadPool>
#include <QTimer>
#include <QWheelEvent>

#include <cmath>
#include <numbers>
#include <utility>

namespace {
constexpr double kMinZoom = 0.001, kMaxZoom = 128; // minZoom() dit le plus petit pour chaque document

using PixelReader = img::PixelSource;

QString cloneSourceHint()
{
    return CanvasWidget::tr("Pour définir la source, sélectionnez un calque de pixels ou choisissez « Tous les calques ».");
}

// Calques à fusionner pour le prélèvement et pour l’incrustation.
std::optional<img::Document> cloneComposite(Session* src, CloneSample sample, bool ignoreAdjustments)
{
    if (sample == CloneSample::CurrentAndBelow && !src->doc().hasActive()) return {};
    img::Document doc = src->doc();
    if (sample == CloneSample::CurrentAndBelow) doc.hideLayersAbove(doc.active());
    if (ignoreAdjustments)
        for (int i = 0; i < doc.layerCount(); ++i)
            if (doc.layer(i).isAdjustment() || doc.layer(i).filterLayer) doc.layer(i).visible = false;
    return doc;
}

// Pixels (prémultipliés) que lit le Tampon de duplication dans le document source, figés maintenant : le calque actif,
// ou l'image fusionnée (avec « Calque actif et inférieurs », sans les calques au-dessus) ; « Ignorer les calques de
// réglage » cache ceux-ci. La cible a pu changer depuis le prélèvement, même dans un autre document.
PixelReader cloneReader(Session* src, CloneSample sample, bool ignoreAdjustments)
{
    if (sample == CloneSample::Current) {
        if (const auto mask = src->filterMaskPainted()) return PixelReader::of(*mask); // le demander par paintTarget le dirait modifié
        const img::Plane* plane = src->paintTarget();
        return plane ? PixelReader::of(*plane) : PixelReader{};
    }
    const auto doc = cloneComposite(src, sample, ignoreAdjustments);
    return doc ? PixelReader::of(img::mergedPlane(*doc)) : PixelReader{};
}

// La source répétée à chaque pas de l'image, comme l'affiche l'Aperçu du motif (PhotoCraft #8883)
PixelReader tiledReader(PixelReader read, int width, int height)
{
    const auto in = [](int v, int n) { return (v % n + n) % n; };
    const bool concurrent = read.concurrent();
    return std::move(PixelReader([read, in, width, height](int x, int y) { return read(in(x, width), in(y, height)); },
                                 [read, in, width, height](const img::DocumentColor& c, int x, int y, float* px) { read.read(c, in(x, width), in(y, height), px); })
                         .setConcurrent(concurrent));
}

// Les copies d'un trait qui part de at, à chaque pas de l'image : ce qui sort par un bord revient par l'autre. Deux images de
// part et d'autre de celle du départ, plus ce que couvre une pointe plus grande que l'image
std::vector<img::Mirror> tileCopies(const img::Rect& image, QPointF at, float size)
{
    const auto reach = [size](int side) { return std::min(2 + static_cast<int>(std::ceil(size / 2 / static_cast<float>(side))), 6); };
    const int nx = reach(image.w), ny = reach(image.h);
    const int bx = static_cast<int>(std::floor(at.x() / image.w)), by = static_cast<int>(std::floor(at.y() / image.h));
    std::vector<img::Mirror> out;
    for (int j = by - ny; j <= by + ny; ++j)
        for (int i = bx - nx; i <= bx + nx; ++i)
            if (i || j) out.push_back({.tx = -static_cast<double>(i) * image.w, .ty = -static_cast<double>(j) * image.h});
    return out;
}

// Le pixel (x, y) de la destination lit la source en point + M · (centre du pixel − ancre) : sans transformation, un
// simple décalage entier ; sinon, bilinéaire sur les pixels prémultipliés (règle de PhotoCraft, Mapping)
PixelReader cloneMapping(PixelReader read, const CloneSlot& slot, QPointF anchor)
{
    const QPointF src = *slot.source;
    if (slot.identity()) {
        const int dx = static_cast<int>(std::lround(anchor.x() - src.x())), dy = static_cast<int>(std::lround(anchor.y() - src.y()));
        return read.shifted(dx, dy);
    }
    const std::array<double, 4> m = slot.matrix();
    const auto exact = [read, m, src, anchor](const img::DocumentColor& c, int x, int y, float* px) {
        const double ddx = x + 0.5 - anchor.x(), ddy = y + 0.5 - anchor.y();
        const double sx = src.x() + m[0] * ddx + m[1] * ddy - 0.5, sy = src.y() + m[2] * ddx + m[3] * ddy - 0.5;
        const int x0 = static_cast<int>(std::floor(sx)), y0 = static_cast<int>(std::floor(sy));
        const double tx = sx - x0, ty = sy - y0;
        const int a = c.format.colors();
        std::fill_n(px, a + 1, 0.0f);
        for (int k = 0; k < 4; ++k) {
            const float w = static_cast<float>((k & 1 ? tx : 1 - tx) * (k & 2 ? ty : 1 - ty));
            float p[5];
            if (w <= 0) continue;
            read.read(c, x0 + (k & 1), y0 + (k >> 1), p);
            for (int i = 0; i < a; ++i) px[i] += p[i] * p[a] * w;
            px[a] += p[a] * w;
        }
        if (px[a] > 0)
            for (int i = 0; i < a; ++i) px[i] /= px[a];
    };
    const auto rgba = [read, m, src, anchor](int x, int y) {
        const double ddx = x + 0.5 - anchor.x(), ddy = y + 0.5 - anchor.y();
        const double sx = src.x() + m[0] * ddx + m[1] * ddy - 0.5, sy = src.y() + m[2] * ddx + m[3] * ddy - 0.5;
        const double fx = std::floor(sx), fy = std::floor(sy);
        const int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
        const double tx = sx - fx, ty = sy - fy;
        const img::Rgba8 p00 = read(x0, y0), p10 = read(x0 + 1, y0), p01 = read(x0, y0 + 1), p11 = read(x0 + 1, y0 + 1);
        const auto mix = [&](uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
            const double top = a + (b - a) * tx, bottom = c + (d - c) * tx;
            return static_cast<uint8_t>(std::clamp(std::lround(top + (bottom - top) * ty), 0L, 255L));
        };
        return img::Rgba8{mix(p00.r, p10.r, p01.r, p11.r), mix(p00.g, p10.g, p01.g, p11.g), mix(p00.b, p10.b, p01.b, p11.b), mix(p00.a, p10.a, p01.a, p11.a)};
    };
    return std::move(PixelReader(rgba, exact).setConcurrent(read.concurrent()));
}

// La partie de la source que lit la zone r de la destination
img::Rect cloneReach(const CloneSlot& slot, QPointF anchor, const img::Rect& r)
{
    const QPointF src = *slot.source;
    if (slot.identity()) return r.translated(static_cast<int>(-std::lround(anchor.x() - src.x())), static_cast<int>(-std::lround(anchor.y() - src.y())));
    const std::array<double, 4> m = slot.matrix();
    double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    for (const int x : {r.x, r.right()})
        for (const int y : {r.y, r.bottom()}) {
            const double dx = x - anchor.x(), dy = y - anchor.y(), sx = src.x() + m[0] * dx + m[1] * dy, sy = src.y() + m[2] * dx + m[3] * dy;
            x0 = std::min(x0, sx), y0 = std::min(y0, sy), x1 = std::max(x1, sx), y1 = std::max(y1, sy);
        }
    const auto whole = [](double v) { return static_cast<int>(std::clamp(std::floor(v), -1e8, 1e8)); };
    return {whole(x0) - 2, whole(y0) - 2, whole(x1) - whole(x0) + 5, whole(y1) - whole(y0) + 5};
}

} // namespace

QBrush checkerBrush()
{
    const Checkerboard& c = Checkerboard::current;
    const int side = c.cell ? c.cell : 8;
    QPixmap pm(2 * side, 2 * side);
    QPainter p(&pm);
    c.paint(p, pm.rect(), side);
    p.end();
    return QBrush(pm);
}

namespace {

img::PointF toPointF(QPointF p)
{
    return {static_cast<float>(p.x()), static_cast<float>(p.y())};
}


QPointF cropCenter(const img::CropFrame& f)
{
    return {f.center().x, f.center().y};
}

QPointF cropPreviewPoint(const img::CropFrame& frame, QPointF shift, QPointF point)
{
    const QPointF center = cropCenter(frame);
    return center + shift + QTransform().rotate(-frame.angle).map(point - center);
}
} // namespace

static bool picksSegments(Tool t);
static constexpr int kGlideMs = 185; // durée d'un palier de zoom

CanvasWidget::CanvasWidget(Session* session, ToolState* tools, QWidget* parent)
    : QWidget(parent), session_(session), tools_(tools)
{
    pyramid_.reset(session->doc().width(), session->doc().height());
    session->backgroundColor = [tools] { return toToolColor(tools->background); };
    session->pickedInks = [tools](img::Rgba8 c) -> std::optional<std::array<float, 4>> {
        for (const bool background : {false, true}) {
            const img::Rgba8 shown = toRgba8(background ? tools->background : tools->foreground);
            if (shown.r != c.r || shown.g != c.g || shown.b != c.b) continue;
            if (const auto inks = tools->pickedValues(background, img::ColorMode::Cmyk)) return inks;
        }
        return std::nullopt;
    };
    session->imageInterpolation = [tools] { return tools->imageInterpolation; };
    session->aimsTypePath = [tools] { return picksSegments(tools->tool) || tools->typePathMoves; };
    connect(this, &CanvasWidget::transformChanged, this, &CanvasWidget::rememberWarpStep);
    connect(qApp, &QApplication::focusChanged, this, [this] { if (stepRun_ != this && !stepBarRun_) stepRun_ = nullptr; }); // une saisie finie
    // Verr. maj échange les curseurs précis et les autres (Préférences › Curseurs)
    connect(&CapsLock::instance(), &CapsLock::changed, this, [this] {
        updateCursorShape();
        update();
    });
    casRest_.setSingleShot(true);
    casRest_.setInterval(150);
    connect(&casRest_, &QTimer::timeout, this, &CanvasWidget::refineContentAware);
    grabGesture(Qt::PinchGesture);
    setAcceptDrops(true); // dégradés du panneau Dégradés (canvasgradient.cpp)
    // Ligne de la règle gardée dans le document ; chaque changement y retourne
    readRuler();
    connect(this, &CanvasWidget::rulerChanged, this, [this] {
        if (drag_ == Drag::Ruler) return; // au relâchement
        storeRuler();
    });
    for (const auto moved : {&Session::rulerCleared, &Session::rulerMoved})
        connect(session, moved, this, [this] {
            if (drag_ != Drag::Ruler) readRuler();
        });
    connect(session, &Session::clippingPreviewChanged, this, [this](img::ClippingPreview mode) {
        if (mode == clippingPreview_) return;
        clippingPreview_ = mode;
        refreshDisplay(true);
        update();
    });
    if (GlView::available()) gl_ = new GlView(this);
    hbar_ = new QScrollBar(Qt::Horizontal, this);
    vbar_ = new QScrollBar(Qt::Vertical, this);
    hbar_->setObjectName(QStringLiteral("canvasHScroll"));
    vbar_->setObjectName(QStringLiteral("canvasVScroll"));
    for (QScrollBar* b : {hbar_, vbar_}) {
        b->setCursor(Qt::ArrowCursor);
        connect(b, &QScrollBar::valueChanged, this, [this, b](int value) {
            if (syncingBars_) return;
            // La vue suit la barre : son bord gauche (haut) est à value pixels du bord de l'image
            const QPointF lead = openArea().topLeft();
            if (b == hbar_) offset_.setX(scrollAxesAligned() ? unrotate(QPointF(lead.x() - value, 0)).x() : lead.x() - value);
            else offset_.setY(lead.y() - value);
            update();
            emit viewChanged();
        });
    }
    // Le carré entre les deux barres : sans lui l'image s'y voyait
    corner_ = new QWidget(this);
    corner_->setObjectName(QStringLiteral("canvasScrollCorner"));
    corner_->setAutoFillBackground(true);
    corner_->setAttribute(Qt::WA_NoMousePropagation);
    corner_->setCursor(Qt::ArrowCursor);
    connect(this, &CanvasWidget::viewChanged, this, &CanvasWidget::updateScrollBars);
    connect(session_, &Session::sizeChanged, this, &CanvasWidget::updateScrollBars, Qt::QueuedConnection);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setTabletTracking(true);
    // Clignotement du point d'insertion du texte
    alternatesTimer_.setSingleShot(true);
    connect(&alternatesTimer_, &QTimer::timeout, this, [this] {
        if (text_ && drag_ == Drag::None && text_->caret != text_->anchor) showGlyphAlternates(std::min(text_->caret, text_->anchor), false);
    });
    edgeTimer_.setInterval(16);
    connect(&edgeTimer_, &QTimer::timeout, this, [this] {
        const double seconds = std::min(edgeClock_.restart() / 1000.0, 0.1);
        if (!edgeScroll(seconds)) edgeTimer_.stop();
    });
    connect(&caretTimer_, &QTimer::timeout, this, [this] {
        caretOn_ = !caretOn_;
        update();
    });
    connect(this, &CanvasWidget::textCaretMoved, this, &CanvasWidget::clearFamilyPreview);
    connect(this, &CanvasWidget::textEditChanged, this, &CanvasWidget::clearFamilyPreview);
    // Les autres vues du document montrent le contour du texte en cours
    connect(this, &CanvasWidget::textEditChanged, this, [this] {
        if (text_) session_->textView = this;
        else if (session_->textView == this) session_->textView = nullptr;
        emit session_->textViewChanged();
    });
    connect(this, &CanvasWidget::textLayoutChanged, session_, &Session::textViewChanged);
    connect(session_, &Session::textViewChanged, this, [this] {
        if (!text_) update();
    });
    connect(session_, &Session::layersChanged, this, &CanvasWidget::clearFamilyPreview);
    connect(session_, &Session::layersChanged, this, [this] {
        if (session_->activeLayerOnly()) update();
    });
    connect(session_, &Session::activeLayerOnlyChanged, this, [this] {
        finishPicture();
        pyramid_.dropReady();
        refreshDisplay(true); // les tuiles composées ailleurs avec l'autre réglage ne valent plus
        pyramid_.invalidate(pyramid_.extent(0));
        update();
        emit pictureChanged();
    });
    // Tout verrouiller valide d'abord un texte neuf en cours de saisie ; vide, il reste ouvert (PhotoCraft commit_before_locking)
    connect(session_, &Session::aboutToLockAll, this, [this] {
        if (text_ && text_->isNew && !text_->mask && !text_->s.trimmed().isEmpty() && std::ranges::count(session_->doc().selectedLayers(), text_->layer)) commitText();
    });
    // Un clic sur un calque du panneau, le même ou un autre, valide le texte en cours de saisie (PhotoCraft #5584)
    connect(session_, &Session::aboutToPickLayer, this, [this](uint64_t uid) {
        if (text_) commitText(text_->layer >= 0 && text_->layer < session_->doc().layerCount() && session_->doc().layer(text_->layer).uid == uid);
    });
    connect(session_, &Session::textStylesChanged, this, [this](const img::TextStyles& before) {
        if (!text_) return;
        editText([&](img::TextContent& t, size_t, size_t) { t = img::followingTextStyles(t, before, session_->doc().textStyles); });
        // Annuler la frappe ne remonte pas avant : le texte y nomme l'ancien style (PhotoCraft #27593)
        text_->undo.clear();
        text_->redo.clear();
        emit textEditChanged();
    });
    connect(session_, &Session::paintTargetChanging, this, [this] {
        cancelContentMoveBox(); // invalide aussi un calcul d'aperçu encore en cours
        if (drag_ == Drag::Paint) {
            drag_ = Drag::None;
            finishPaint(true);
        } else if (drag_ == Drag::Patch) {
            endPatchDrag();
        } else if (drag_ == Drag::RedEye || (drag_ == Drag::Gradient && !gradientLive_)) {
            drag_ = Drag::None;
            session_->followLinks();
            update();
        }
    });
    for (auto signal : {&CanvasWidget::viewChanged, &CanvasWidget::transformChanged})
        connect(this, signal, this, [this] { syncObjectFinder(); });
    connect(session_, &Session::layersChanged, this, [this] { syncObjectFinder(); });
    connect(session_, &Session::healed, this, [this] {
        // Un trait se peignait par-dessus leurs aperçus : il repart de leur résultat
        if (!heal_ || heal_->remove || drag_ != Drag::Paint) return;
        const img::Plane* target = session_->paintTarget();
        if (!target) return;
        heal_->before = *target;
        if (strokeUndo_) strokeUndo_->mark = session_->strokeMark();
        if (heal_->sourceOf) heal_->source = heal_->sourceOf(heal_->before);
        if (heal_->spot) return;
        heal_->pending = heal_->mask.bounds().intersected(session_->doc().bounds());
        if (!heal_->pending.empty()) healPreview_.start();
    });
    const auto paintCursor = [this] {
        if (!tools_->painting() && tools_->tool != Tool::MagicEraser) return;
        updateCursorShape();
        if (tools_->painting()) update(brushCursorRect(lastPos_) | footprintRect());
    };
    connect(session_, &Session::historyChanged, this, [this, paintCursor] {
        if (tools_->tool == Tool::HistoryBrush) paintCursor();
    });
    connect(session_, &Session::layersChanged, this, paintCursor);
    // Un texte posé ou retiré sous un pointeur immobile change ce qu'un clic y ferait (PhotoCraft #12060)
    connect(session_, &Session::layersChanged, this, [this] {
        if (tools_->tool == Tool::Type && hover_ && drag_ == Drag::None) updateCursorShape();
    });
    const auto resetFrame = [this] {
        frameContentBox_.reset();
        if (drag_ == Drag::FrameEdit) cancelFrameDrag();
        shapeBoxCancel();
    };
    connect(session_, &Session::layersChanged, this, resetFrame);
    connect(session_, &Session::pixelsChanged, this, resetFrame);
    connect(session_, &Session::gradientSelectionChanged, this, [this] {
        const auto sel = liveGradientSelection();
        liveFocus_ = sel.index < 0 ? LiveHit{} : LiveHit{sel.midpoint ? LivePart::Midpoint : LivePart::Stop, sel.index};
        update();
    });
    connect(session_, &Session::pixelsChanged, this, &CanvasWidget::clearFamilyPreview);
    connect(session_, &Session::pixelsChanged, this, &CanvasWidget::onPixelsChanged);
    connect(session_, &Session::liveViewsWanted, this, &CanvasWidget::askLive);
    connect(session_, &Session::liveGestureAsked, this, [this](bool& unseen) { unseen = unseen || (drag_ == Drag::Gradient && gradientStarted_ && !gradientLive_); });
    connect(session_, &Session::liveLinksChanged, this, &CanvasWidget::showLiveLinks);
    liveTimer_.setSingleShot(true);
    liveTimer_.setInterval(40);
    connect(&liveTimer_, &QTimer::timeout, this, &CanvasWidget::redrawLive);
    connect(this, &CanvasWidget::transformChanged, session_, &Session::followLinks);
    connect(this, &CanvasWidget::viewChanged, this, [this] {
        if (session_->showsLive()) session_->followLinks(); // une autre partie de l'image
    });
    connect(session_, &Session::layerDropChanged, this, [this] {
        onPixelsChanged(session_->docRect());
        session_->followLinks();
    });
    connect(session_, &Session::selectionChanged, this, &CanvasWidget::onSelectionChanged);
    connect(session_, &Session::countsChanged, this, qOverload<>(&QWidget::update));
    connect(session_, &Session::notesChanged, this, qOverload<>(&QWidget::update));
    // Tracés : après une annulation ou un changement de tracé, le tracé en cours et les points choisis qui
    // n'existent plus sont oubliés
    connect(session_, &Session::slicesChanged, this, qOverload<>(&QWidget::update));
    connect(session_, &Session::guidesChanged, this, [this] {
        std::erase_if(selectedGuides_, [this](int i) { return i >= static_cast<int>(session_->doc().guides.size()); });
        update();
    });
    connect(this, &CanvasWidget::pathSelectionChanged, session_, &Session::endNudges);
    // Le trait de Plume libre appartient au document et au tracé choisis au départ.
    connect(session_, &Session::historyChanged, this, &CanvasWidget::cancelFreeform);
    // Annuler jusqu'avant la reprise ou le premier point abandonne le dessin de la Plume, sans choisir le tracé (PhotoCraft
    // remove_last, drop_draft)
    connect(session_, &Session::historyChanged, this, &CanvasWidget::penAgain);
    connect(session_, &Session::historyChanged, this, [this] {
        const img::History& h = session_->history();
        if (penSub_ < 0 || drag_ == Drag::PathEdit || h.index() < 0 || h.stateId(h.index()) > penBase_) return;
        penEnd(false);
        pathSel_.clear();
        session_->editPath(-1);
        emit pathSelectionChanged();
        update();
    });
    connect(session_, &Session::layersChanged, this, [this] {
        if (!freeform_.empty() && session_->doc().activeOrNone() != freeformLayer_) cancelFreeform();
        trackDrawnShape();
        // Un autre calque choisi : au retour, le cadre entoure tout le tracé
        if (const img::Document& d = session_->doc(); addedComponent_.layer && (d.selectedLayers().size() > 1 || !d.activeLayer() || d.activeLayer()->uid != addedComponent_.layer)) addedComponent_ = {};
        if (!shapePutAway()) shapeAway_ = 0;
    });
    connect(session_, &Session::pathsChanged, this, [this] {
        const img::Path* p = currentPath();
        if (!shapePutAway()) shapeAway_ = 0;
        if (!freeform_.empty() && (session_->activePath() != freeformTarget_ || (p && *p != pathStart_))) cancelFreeform();
        if (drag_ != Drag::PathEdit) {
            if (anchorsHidden_ != session_->activePath()) anchorsHidden_ = -1;
            // Les points choisis sur la forme d'un calque ne passent pas au tracé enregistré qu'on retrouve en le quittant
            if (std::exchange(pathSelOf_, session_->editedPath()) == Session::kLayerPath && session_->editedPath() >= 0) pathSel_.clear();
            if (!p || penSub_ >= static_cast<int>(p->subpaths.size()) || (penSub_ >= 0 && p->subpaths[static_cast<size_t>(penSub_)].closed)) penSub_ = -1;
            std::erase_if(pathSel_, [&](const std::pair<int, int>& k) {
                return !p || k.first >= static_cast<int>(p->subpaths.size()) || k.second >= static_cast<int>(p->subpaths[static_cast<size_t>(k.first)].knots.size());
            });
        }
        update();
    });
    connect(session_, &Session::samplersChanged, this, [this] { update(); });
    connect(session_, &Session::sizeChanged, this, &CanvasWidget::onSizeChanged);
    // Outil Zoom, « Zoom animé » : le bouton maintenu sans bouger zoome en continu après un court instant
    flickClock_.start();
    flickTimer_.setInterval(16);
    flickTimer_.setTimerType(Qt::PreciseTimer);
    connect(&flickTimer_, &QTimer::timeout, this, &CanvasWidget::flickStep);
    zoomHoldTimer_.setInterval(16);
    connect(&zoomHoldTimer_, &QTimer::timeout, this, [this] {
        if (drag_ != Drag::Zoom || (zoomGesture_ != ZoomGesture::Click && zoomGesture_ != ZoomGesture::Hold)) {
            zoomHoldTimer_.stop();
            return;
        }
        if (zoomClock_.elapsed() < 300) return;
        zoomGesture_ = ZoomGesture::Hold;
        // Le zoom double en un peu plus d'une demi-seconde
        zoomToolAt(zoom_ * std::pow(2.0, (zoomOutGesture_ ? -16.0 : 16.0) / 600.0), zoomPress_);
    });
    glideTimer_.setInterval(16);
    glideTimer_.setTimerType(Qt::PreciseTimer);
    connect(&glideTimer_, &QTimer::timeout, this, [this] {
        if (!glide_ || glide_->to != zoom_ || glide_->toOffset != offset_ || glide_->clock.elapsed() >= kGlideMs) endGlide();
        else update();
    });
    healPreview_.setSingleShot(true);
    healPreview_.setInterval(16);
    connect(&healPreview_, &QTimer::timeout, this, &CanvasWidget::previewHealing);
    // Aérographe : pointeur immobile, le trait continue de s'accumuler
    airTimer_.setInterval(25);
    connect(&airTimer_, &QTimer::timeout, this, [this] {
        const bool air = stroke_ ? stroke_->settings().buildUp : mixer_ ? mixer_->settings().buildUp : retouch_ && retouch_->settings().buildUp;
        if (drag_ != Drag::Paint || !air) {
            airTimer_.stop();
            return;
        }
        const double ms = strokeMs();
        if (tape_ && !tape_->empty()) tape_->back().held = ms;
        holdAirbrush(ms);
        if (smoother_) showTail();
    });
    // Forme d'historique artistique : le bouton maintenu fait partir de nouveaux traits
    artTimer_.setInterval(16);
    connect(&artTimer_, &QTimer::timeout, this, [this] {
        if (drag_ == Drag::Paint && art_ && artHold_) artHold(artHold_->last());
        else artTimer_.stop();
    });
    hoverTimer_.setSingleShot(true);
    connect(&hoverTimer_, &QTimer::timeout, this, [this] {
        hoverClock_.start();
        emit hoverChanged(toDoc(unrotate(hoverAt_)));
    });
    tailTimer_.setSingleShot(true);
    tailTimer_.setTimerType(Qt::PreciseTimer);
    connect(&tailTimer_, &QTimer::timeout, this, [this] {
        if (drag_ == Drag::Paint && smoother_) showTail();
    });
    // Rattrapage du trait : le pointeur arrêté, le pinceau continue d'avancer avec le temps
    smoothTimer_.setInterval(16);
    connect(&smoothTimer_, &QTimer::timeout, this, [this] {
        if (drag_ != Drag::Paint || !smoother_ || !smoother_->waiting() || !smoother_->smoother().last()) {
            smoothTimer_.stop();
            return;
        }
        const qint64 now = strokeClock_.nsecsElapsed();
        if (now - moveNs_ < 40'000'000) return; // le pointeur bouge encore
        if (!strokeTimed()) {
            std::vector<img::SmoothPoint> out;
            smoother_->settle(out);
            for (const img::SmoothPoint& q : out) paintSegment(static_cast<float>(q.x), static_cast<float>(q.y), q.pressure, pacedPose(q));
            if (mirrorSmoother_) {
                out.clear();
                mirrorSmoother_->settle(out);
                paintMirror(out);
            }
            showTail(); // la fin provisoire reste montrée, à jour du dernier point reçu
            smoothTimer_.stop();
            return;
        }
        img::SmoothPoint p = *smoother_->smoother().last();
        p.time = static_cast<double>(now) / 1e6;
        paintThrough(p);
    });
    antsTimer_.setInterval(kAntsStepMs);
    connect(&antsTimer_, &QTimer::timeout, this, [this] {
        antsPhase_ = (antsPhase_ + 1) & 7;
        if (!isVisible()) return;
        if (session_->transformingSelection() || camBox_) {
            if (extras_.selectionEdges && !transformedAnts_.isEmpty()) update(transformedAnts_);
        } else updateSelectionArea();
    });
    onSelectionChanged();
    updateCursorShape();
}

// ---------------------------------------------------------------- affichage

void CanvasWidget::update()
{
    QWidget::update();
    if (gl_) gl_->update();
}

QPolygonF CanvasWidget::visibleDocArea() const
{
    QPolygonF poly;
    const QRectF r = viewRect();
    for (QPointF corner : {r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()}) poly << toDoc(unrotate(corner));
    return poly;
}

bool CanvasWidget::hasUnfinishedEdit() const
{
    return isTransforming() || isEditingText() || cropPending() || pquad_ || contentMoveBoxUp() || removeWaiting() > 0 || polygon_ || penSub_ >= 0 ||
           !freeform_.empty() || pointerBusy();
}

// Les barres de défilement ne se voient qu'en mode standard (PhotoCraft #31565)
void CanvasWidget::setScreenMode(int mode)
{
    if (std::exchange(screenMode_, mode) == mode) return;
    hbar_->setVisible(mode == 0);
    vbar_->setVisible(mode == 0);
    corner_->setVisible(mode == 0);
    updateScrollBars();
    update();
}

void CanvasWidget::centerOn(QPointF docPoint)
{
    followSize();
    if (cropPending() && !tools_->crop.classic) docPoint = cropPreviewPoint(crop_, cropShift_, docPoint);
    offset_ = QRectF(viewRect()).center() - docPoint * zoom_;
    update();
    emit viewChanged();
}

void CanvasWidget::zoomToRect(const QRectF& box, bool fill)
{
    // Les côtés à l'écran tiennent compte de la rotation et du format des pixels.
    const QTransform view = viewRotation();
    const QPointF a = view.map(QPointF(box.width(), 0)) - view.map(QPointF()), b = view.map(QPointF(0, box.height())) - view.map(QPointF());
    const double area = std::abs(a.x() * b.y() - a.y() * b.x());
    const double before = zoom_;
    const QSize shown = viewRect().size();
    if (box.isEmpty() || shown.isEmpty()) zoom_ = screenzoom::scale(nextZoomStop(shownZoom(), true), *this);
    else zoom_ = boundedZoom(fill ? std::max(std::abs(shown.width() * b.y()) + std::abs(shown.height() * b.x()), std::abs(shown.width() * a.y()) + std::abs(shown.height() * a.x())) / area
                                   : std::min(shown.width() / (std::abs(a.x()) + std::abs(b.x())), shown.height() / (std::abs(a.y()) + std::abs(b.y()))));
    centerOn(box.center());
    if (zoom_ != before) emit zoomChanged(zoom_);
}

void CanvasWidget::keepInEdges()
{
    if (!scrollAxesAligned()) return;
    const QRectF open = openArea();
    const auto keep = [](double offset, double image, double view) { return std::clamp(offset, std::min(0.0, view - image), std::max(0.0, view - image)); };
    const QPointF shown = viewRotation().map(offset_) - open.topLeft();
    offset_ = unrotate(open.topLeft() + QPointF(keep(shown.x(), session_->doc().width() * zoom_ * viewStretch(), open.width()),
                                                keep(shown.y(), session_->doc().height() * zoom_, open.height())));
    update();
    emit viewChanged();
}

QTransform CanvasWidget::viewRotation() const
{
    // Rotation de l'affichage et correction du format des pixels (pixels étirés en largeur), autour du centre
    if (!viewTransformed()) return {};
    const QPointF c = QRectF(viewRect()).center();
    // L'aperçu redresse le cadre avant la correction du format des pixels et la symétrie.
    // La rotation temporaire ne fait pas partie de celle que les fenêtres peuvent partager.
    QTransform view = QTransform::fromTranslate(c.x(), c.y()).scale(viewFlipped_ ? -1 : 1, 1).rotate(viewAngle_).scale(viewStretch(), 1).translate(-c.x(), -c.y());
    if (cropPending() && !tools_->crop.classic) {
        const QPointF pivot = fromDoc(cropCenter(crop_)), at = pivot + cropShift_ * zoom_;
        view = QTransform::fromTranslate(at.x(), at.y()).rotate(-crop_.angle).translate(-pivot.x(), -pivot.y()) * view;
    }
    return view;
}

void CanvasWidget::setViewFlipped(bool on)
{
    if (on == viewFlipped_) return;
    viewFlipped_ = on;
    update();
    emit viewChanged();
}

void CanvasWidget::setPixelArtPreview(bool on)
{
    if (on == pixelArt_) return;
    pixelArt_ = on;
    pyramid_.setSampled(on);
    update();
    if (gl_) gl_->update();
}

// Le document que la vue compose : doc, ou sa copie où seul paraît le calque actif. D'autres calques masqués périment l'image
const img::Document& CanvasWidget::alone(const img::Document& doc, std::optional<img::Document>& copy)
{
    std::vector<uint64_t> hidden;
    const img::Layer* active = session_->activeLayerOnly() ? session_->doc().activeLayer() : nullptr;
    if (active) hidden = copy.emplace(doc).hideBeside(active->uid, session_->doc());
    if (hidden != besideHidden_) {
        besideHidden_ = std::move(hidden);
        pyramid_.invalidate(pyramid_.extent(0));
    }
    return active ? *copy : doc;
}

void CanvasWidget::setPatternPreview(bool on)
{
    session_->setWrapMoves(on);
    if (on == patternPreview_) return;
    patternPreview_ = on;
    update();
    if (gl_) gl_->update();
}

void CanvasWidget::setProof(img::ProofKind kind, bool on)
{
    img::ViewColor v = viewColor_;
    // Un autre genre d'épreuve reprend les réglages par défaut ; ceux de Personnalisé… restent tant qu'on y est
    if (kind != v.setup.kind) v.setup = {kind, {}, img::RenderingIntent::RelativeColorimetric, true, false};
    v.proof = on;
    setViewColor(v);
}

void CanvasWidget::setViewColor(const img::ViewColor& v)
{
    if (v == viewColor_) return;
    viewColor_ = v;
    update();
    emit viewChanged();
    emit viewColorChanged();
}

// Le mode, le profil, l'épreuve ou Couleurs… ont-ils changé depuis la dernière image ? Rien à faire d'ordinaire
void CanvasWidget::refreshDisplay(bool force)
{
    if (clippingPreview_ != img::ClippingPreview::None) {
        if (force) setTilesFilter(pyramid_);
        return;
    }
    const img::DocumentColor& c = session_->doc().color;
    const img::ColorSettings& set = img::colorSettings();
    const bool same = shownColor_.format == c.format && shownColor_.profile == c.profile && shownColor_.duotone == c.duotone && shownView_ == viewColor_ &&
                      shownSettings_ == set;
    if (!force && same) return;
    cropOutside_.reset();
    // L'engraissement des tons directs et le gamma des textes changent l'image même, pas le filtre
    if (shownSettings_.spotDotGain != set.spotDotGain || shownSettings_.textGamma != set.textGamma || shownSettings_.textGammaOn != set.textGammaOn) pyramid_.invalidate(pyramid_.extent(0));
    shownColor_ = c;
    shownView_ = viewColor_;
    shownSettings_ = set;
    const bool was = filtered_;
    img::DisplayFilter f = img::displayFilter(c, viewColor_);
    filtered_ = static_cast<bool>(f);
    displayedKey_ = 0;
    if (!force && !was && !filtered_) return;
    filter_ = std::move(f);
    setTilesFilter(pyramid_);
}

void CanvasWidget::setTilesFilter(img::Pyramid& tiles) const
{
    if (clippingPreview_ != img::ClippingPreview::None) {
        tiles.setDisplayFilter({}, [mode = clippingPreview_](const img::Document& doc, img::Rect r, uint8_t* out, std::ptrdiff_t stride) {
            img::compositeClipping(doc, mode, r, out, stride);
        });
        return;
    }
    const img::DocumentColor& c = session_->doc().color;
    if (c.format.sample != img::SampleType::F32 || viewColor_.hdr.identity()) {
        tiles.setDisplayFilter(filter_);
        return;
    }
    // Aperçu 32 bits : l'exposition se règle sur les valeurs exactes, où les tons dépassent 1
    img::ViewColor plain = viewColor_;
    plain.hdr = {};
    tiles.setDisplayFilter(img::displayFilter(c, plain), [hdr = viewColor_.hdr](const img::Document& d, img::Rect r, uint8_t* out, std::ptrdiff_t stride) {
        img::compositeExposed(d, hdr, r, out, stride);
    });
}

// Image du document peinte hors de la pyramide (transformation, déformations, incrustation) : aux couleurs de l'écran.
// La dernière est gardée : la même image est repeinte à chaque mouvement.
QImage CanvasWidget::displayed(const QImage& image)
{
    if (!filtered_ || image.isNull()) return image;
    if (displayedKey_ != image.cacheKey()) {
        displayedKey_ = image.cacheKey();
        displayed_ = image.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
        filter_(displayed_.bits(), displayed_.width(), displayed_.height(), displayed_.bytesPerLine());
    }
    return displayed_;
}

void CanvasWidget::setPixelAspect(double ratio, bool correction)
{
    ratio = std::clamp(ratio, 0.1, 10.0);
    if (ratio == pixelAspect_ && correction == aspectCorrection_) return;
    // Le coin haut gauche de l'image affichée reste en place, vue tournée ou retournée comprise (PhotoCraft #32407)
    const auto corner = [this] {
        const QSizeF size(session_->doc().width() * zoom_, session_->doc().height() * zoom_);
        return viewRotation().mapRect(QRectF(offset_, size)).topLeft();
    };
    const QPointF before = corner();
    pixelAspect_ = ratio;
    aspectCorrection_ = correction;
    if (isVisible()) {
        const QTransform back = viewRotation().inverted();
        offset_ += back.map(before) - back.map(corner());
    }
    update();
    emit viewChanged();
}

QPointF CanvasWidget::unrotate(QPointF widgetPos) const
{
    return !viewTransformed() ? widgetPos : viewRotation().inverted().map(widgetPos);
}

// Les flèches suivent l'écran. La longueur reste de 1 ou 10 pixels du document à tout zoom.
QPointF CanvasWidget::nudgeInView(QPoint delta) const
{
    const QPointF d = unrotate(QPointF(delta)) - unrotate(QPointF());
    const double length = std::hypot(d.x(), d.y());
    return length > 0 ? d * (delta.manhattanLength() / length) : QPointF();
}

void CanvasWidget::setViewAngle(double degrees)
{
    if (!std::isfinite(degrees)) return;
    // Entre -180 et 180, comme le champ de Photoshop
    degrees = std::remainder(degrees, 360.0);
    if (std::abs(degrees) < 1e-9) degrees = 0;
    if (degrees == viewAngle_) return;
    // Le point du document sous le centre de la vue reste en place
    viewAngle_ = degrees;
    update();
    emit viewAngleChanged(viewAngle_);
    emit viewChanged();
}

void CanvasWidget::update(const QRect& r)
{
    if (viewTransformed()) {
        QWidget::update(viewRotation().mapRect(QRectF(r)).toAlignedRect().adjusted(-1, -1, 1, 1));
        if (gl_) gl_->update();
        return;
    }
    QWidget::update(r);
    if (gl_) gl_->update();
}

bool CanvasWidget::composesPlainly() const
{
    const img::DocumentColor& c = session_->doc().color;
    return clippingPreview_ == img::ClippingPreview::None && !session_->activeLayerOnly() && (c.format.sample != img::SampleType::F32 || viewColor_.hdr.identity());
}

CanvasWidget::~CanvasWidget()
{
    disconnect(qApp, nullptr, this, nullptr); // ~QWidget rend la saisie : focusChanged lirait une vue déjà détruite
    brushPreview_.reset(); // attend son fil
    if (casStop_) *casStop_ = true;
    if (apart_) stopping_.push_back(std::move(apart_));
    for (const auto& job : stopping_) job->cancel = true;
    for (const auto& job : stopping_) job->thread.join();
}

img::Rect CanvasWidget::seen() const
{
    const QRectF open = openArea();
    QRectF doc;
    for (const QPointF& corner : {open.topLeft(), open.topRight(), open.bottomLeft(), open.bottomRight()}) {
        const QPointF at = toDoc(unrotate(corner));
        doc = doc.isNull() ? QRectF(at, QSizeF(1e-3, 1e-3)) : doc.united(QRectF(at, QSizeF(1e-3, 1e-3)));
    }
    return img::Rect{qFloor(doc.left()), qFloor(doc.top()), qCeil(doc.width()) + 1, qCeil(doc.height()) + 1}.intersected(session_->doc().bounds());
}

img::Rect CanvasWidget::composedFor(const img::Rect& r, double zoom, const img::Rect& bounds)
{
    const img::Rect wide = img::Rect{r.x - 2, r.y - 2, r.w + 4, r.h + 4}.intersected(bounds); // autour, pour l'interpolation
    if (r.empty() || wide.empty()) return {};
    // Une tuile réduite de la vue est composée en entier à la taille réelle
    int side = img::kTile;
    for (double z = zoom; z <= 0.5 * (1 + 1e-9) && side < std::max(bounds.w, bounds.h); z *= 2) side *= 2;
    const int x = wide.x / side * side, y = wide.y / side * side;
    return img::Rect{x, y, (wide.right() + side - 1) / side * side - x, (wide.bottom() + side - 1) / side * side - y}.intersected(bounds);
}

bool CanvasWidget::composesApart() const
{
    const img::Document& doc = session_->doc();
    const bool still = drag_ == Drag::None || draftsGesture() || drag_ == Drag::LiveGradient || (drag_ == Drag::Gradient && gradientLive_);
    return still && !patternPreview_ && !text_ && isVisible() && (doc.filterMargin() >= 0 || wideLate_) && static_cast<int64_t>(doc.width()) * doc.height() > LivePreview::kSmallArea &&
           composesPlainly() && !session_->layerDropPreview() && !frameDrag_.shown && !familyPreview_.shown && !isTransforming() && pyramid_.allocatedTiles() > 0;
}

// Un changement qui oblige à recomposer sur place plus de wideArea pixels
bool CanvasWidget::changesWide(const img::Rect& r) const
{
    if (static_cast<int64_t>(r.w) * r.h <= wideArea || pyramid_.look().source) return false;
    const img::Rect again = composedFor(seen(), zoom_ * devicePixelRatioF(), session_->doc().bounds()).intersected(r);
    return static_cast<int64_t>(again.w) * again.h > wideArea;
}

bool CanvasWidget::draftsGesture() const
{
    // Un déplacement change une grande surface à chaque pas : une ébauche dès qu'un réglage ou un filtre fait composer à part
    if (drag_ == Drag::MoveLayer) return session_->doc().filterMargin() >= 0;
    return drag_ == Drag::Paint && (session_->grayTarget() || session_->allColorsTargeted()) && session_->doc().readsWholeImage();
}

void CanvasWidget::stopApart()
{
    if (!apart_) return;
    if (apart_->draft || apart_->settles) drafted_ = true;
    if (!apart_->settles) late_ |= apart_->changed;
    apart_->cancel = true;
    stopping_.push_back(std::move(apart_));
}

void CanvasWidget::composeApart()
{
    const bool draft = draftsGesture();
    if (apart_ && draft && !apart_->draft) { // le geste n'attend pas l'image exacte d'avant lui
        stopApart();
        drafted_ = true;
    } else if (apart_ && !draft && apart_->draft) {
        stopApart();
    }
    if (apart_ || stopping_.size() > 1) return; // pas plus de deux images à la fois : le dernier arrêté relancera
    const img::Rect wanted = composedFor(seen(), zoom_ * devicePixelRatioF(), session_->doc().bounds());
    if (wanted.empty()) return finishPicture();
    apart_ = std::make_unique<Apart>();
    Apart* const job = apart_.get();
    job->changed = std::exchange(late_, {});
    if (!draft && std::exchange(drafted_, false)) {
        job->changed = session_->docRect();
        job->settles = true;
    }
    job->draft = draft;
    job->covered = {wanted};
    int level = 0; // d'un million et demi de pixels au plus
    if (draft)
        while ((static_cast<int64_t>(session_->doc().width()) >> level) * (session_->doc().height() >> level) > 3 << 19) ++level;
    // Le document est copié (tuiles partagées) : ce fil ne lit plus la session
    job->thread = std::thread(img::withColorSettings([this, job, level, doc = session_->shownDocument()] {
        try {
            const img::CancelScope scope(&job->cancel);
            job->pixels = img::draftTiles(doc, job->covered, level);
        } catch (const img::Cancelled&) {
        } catch (const std::bad_alloc&) {
        }
        QMetaObject::invokeMethod(this, [this, job] { apartDone(job); }, Qt::QueuedConnection);
    }));
}

void CanvasWidget::apartDone(const Apart* job)
{
    if (apart_.get() != job) {
        const auto at = std::find_if(stopping_.begin(), stopping_.end(), [job](const auto& j) { return j.get() == job; });
        if (at == stopping_.end()) return;
        (*at)->thread.join();
        stopping_.erase(at);
        if (!late_.isEmpty() || drafted_) update();
        return;
    }
    const std::unique_ptr<Apart> done = std::move(apart_);
    done->thread.join();
    drafted_ = drafted_ || done->draft;
    if (!done->pixels) { // mémoire insuffisante : comme avant, tuile par tuile
        late_ |= done->changed;
        return finishPicture();
    }
    pyramid_.setReady(done->pixels, done->covered);
    readyExact_ = !done->draft;
    pyramid_.invalidate(toRect(done->changed));
    if (late_.isEmpty()) wideLate_ = false;
    apartReady_ = session_->doc().filterMargin() < 0;
    update(); // le document a changé depuis : cette image se montre, et la suivante se compose
    emit pictureChanged();
    if (hover_ && !pictureLate() && session_->doc().readsWholeImage()) reportHover(hoverAt_); // la lecture qui attendait
}

void CanvasWidget::finishPicture()
{
    wideLate_ = false;
    if (!pictureLate()) return;
    stopApart();
    QRect changed = std::exchange(late_, {});
    if (std::exchange(drafted_, false)) changed = session_->docRect();
    pyramid_.dropReady(); // l'image d'avant
    pyramid_.invalidate(toRect(changed));
    update();
}

void CanvasWidget::askLive(LiveViews& views)
{
    if (!isVisible()) return;
    refreshDisplay();
    auto p = std::make_shared<LivePicture>();
    p->view = this;
    p->level = pyramid_.levelFor(zoom_ * devicePixelRatioF());
    const int around = 2 << p->level; // pour l'interpolation
    const img::Rect r = patternPreview_ ? session_->doc().bounds() : seen();
    if (r.empty()) return;
    p->seen = img::Rect{r.x - around, r.y - around, r.w + 2 * around, r.h + 2 * around}.intersected(session_->doc().bounds());
    p->look = pyramid_.look();
    p->lookStamp = pyramid_.lookStamp();
    // Sous un calque de filtre, chaque changement périme toute la vue
    p->composed = composesPlainly() && session_->doc().filterMargin() < 0 && !previewsInPlace() && !session_->layerDropPreview() && !frameDrag_.shown && !familyPreview_.shown &&
                  (drag_ != Drag::Paint || session_->allColorsTargeted()) && !liveWide_;
    views.pictures.push_back(std::move(p));
    sinceLive_.clear();
    const TransformState& t = tools_->transform;
    if (drag_ == Drag::Gradient && gradientStarted_ && !gradientLive_) views.gesture = session_->gradientGesture(pressDoc_, gradientEnd(), gradientOptions());
    if (!isTransforming()) return;
    if (t.puppet) views.gesture = session_->puppetGesture(t.puppet->warp, transformMethod());
    else if (t.perspective) views.gesture = session_->perspectiveGesture(t.perspective->planes, transformMethod());
    else if (t.contentAware)
        if (const QRect dst = contentAwareTarget(); dst != session_->floatingRect() && !dst.isEmpty())
            views.gesture = session_->contentAwareGesture(dst, contentAwareImage(dst.size()), session_->docColor(toRgba8(tools_->background)));
    if (t.typeWarp) {
        showStoredWarp();
        const QPointF by = t.typeShift();
        views.transform = {img::homographyOf(img::Affine::translation(by.x(), by.y())), previewMethod(), std::nullopt, false};
        return;
    }
    if (t.puppet || t.perspective || t.contentAware || t.isIdentity()) return;
    const auto h = t.docProjection();
    const auto carried = t.carriedWarp();
    const auto& grid = t.held ? carried : t.warp;
    const auto landed = h && !grid ? session_->landing(*h) : std::nullopt;
    if (h && (!t.held || grid)) views.transform = {landed ? img::homographyOf(*landed) : *h, previewMethod(), grid, tools_->imageInterpolation == img::Resample::Nearest};
}

void CanvasWidget::showLiveLinks(const std::vector<img::Rect>& areas, const LiveViews& views)
{
    img::Rect r;
    for (const img::Rect& one : areas) r = r.united(one);
    if (composesApart()) {
        late_ |= toQRect(r);
        return updateShown(r);
    }
    finishPicture();
    if (pyramid_.dropReady()) pyramid_.invalidate(pyramid_.extent(0));
    for (const img::Rect& one : areas) pyramid_.invalidate(one);
    for (const auto& p : views.pictures)
        if (p->view == this && p->composed && p->lookStamp == pyramid_.lookStamp())
            pyramid_.take(p->tiles, [this](const img::Rect& tile) { return std::ranges::any_of(sinceLive_, [&](const img::Rect& c) { return !c.intersected(tile).empty(); }); });
    // Un geste sur toute la vue, comme le déplacement d'un grand calque, périme les tuiles avant leur arrivée : inutile de les composer
    img::Rect touched;
    for (const img::Rect& c : sinceLive_) touched = touched.united(c);
    const img::Rect view = seen();
    touched = touched.intersected(view);
    liveWide_ = !views.pictures.empty() && static_cast<int64_t>(touched.w) * touched.h * 2 > static_cast<int64_t>(view.w) * view.h;
    // Le geste a continué : les tuiles qu'il touche se recomposeront une seule fois, avec son prochain mouvement
    liveUnshown_ = liveUnshown_.united(r);
    if (sinceLive_.empty() || views.pictures.empty()) redrawLive();
    else if (!liveTimer_.isActive()) liveTimer_.start();
}

void CanvasWidget::redrawLive()
{
    liveTimer_.stop();
    updateShown(std::exchange(liveUnshown_, {}));
}

void CanvasWidget::showLateStroke()
{
    constexpr qint64 kLongestNs = 50'000'000;
    if (!strokeUnshown_ || !isVisible() || strokeClock_.nsecsElapsed() - strokeShownNs_ < std::max(kLongestNs, 4 * strokeFrameNs_)) return;
    if (heal_) previewHealing(); // son minuteur attend lui aussi
    const qint64 from = strokeClock_.nsecsElapsed();
    if (gl_) gl_->repaint();
    else repaint();
    strokeShownNs_ = strokeClock_.nsecsElapsed();
    strokeFrameNs_ = strokeShownNs_ - from;
}

void CanvasWidget::showReady(std::shared_ptr<const img::TileBuffer> pixels, std::vector<img::Rect> covered, bool fresh)
{
    finishPicture();
    apartReady_ = false;
    pyramid_.setReady(std::move(pixels), std::move(covered));
    readyExact_ = false;
    if (!fresh) return;
    pyramid_.invalidate(pyramid_.extent(0));
    update();
    emit pictureChanged();
}

void CanvasWidget::onPixelsChanged(const QRect& changed)
{
    if (changesWide(toRect(changed))) wideLate_ = true;
    const bool apart = composesApart();
    if (!apart) {
        finishPicture();
        // Composée ici d'après le document, l'image n'a rien à refaire hors de ce qui change
        if (pyramid_.dropReady() && !readyExact_) pyramid_.invalidate(pyramid_.extent(0));
    }
    strokeUnshown_ = drag_ == Drag::Paint;
    cropOutside_.reset();
    syncObjectFinder(true);
    clearTransformPreview();
    warpPreviewOf_.reset();
    quickMaskBounds_.reset();
    // Un changement de la pile, même hors de la vue, peut atteindre les tuiles voisines.
    std::vector<img::Document::EffectFrame> frames = session_->doc().effectFrames();
    QRect r = toQRect(repaintedArea(session_->doc(), frames, effectFrames_, toRect(changed)));
    if (apart && draftsGesture() && !changed.isEmpty()) { // le reste de l'image changera à peine : il attend la fin du geste
        const int around = session_->doc().styleMargin() + 2;
        r = changed.adjusted(-around, -around, around, around).intersected(session_->docRect());
        drafted_ = true;
    }
    effectFrames_ = std::move(frames);
    if (r.isEmpty()) return;
    if (session_->computesLive()) sinceLive_.push_back(toRect(r));
    if (!liveUnshown_.empty()) redrawLive();
    if (apart) late_ |= r;
    else pyramid_.invalidate(toRect(r));
    const QRectF view(fromDoc(r.topLeft()), QSizeF(r.width() * zoom_, r.height() * zoom_));
    update(view.toAlignedRect().adjusted(-2, -2, 2, 2));
    // Une retouche au centre peut inverser la couleur de tout le contour.
    if (hover_ && drag_ == Drag::None && showsBrush() && view.adjusted(-33, -33, 33, 33).contains(lastPos_)) update(brushCursorRect(lastPos_));
}

// Recomposer seulement si la boîte, la grille ou le rééchantillonnage a changé. La pyramide
// commune aux vues logicielle et OpenGL doit oublier la dernière position, y compris à l'annulation.
void CanvasWidget::clearTransformPreview()
{
    if (!maskedPreview_.shown) return;
    maskedPreview_.shown.reset();
    pyramid_.invalidate(pyramid_.extent(0));
}

bool CanvasWidget::previewsInPlace() const
{
    const TransformState& t = tools_->transform;
    if (t.puppet || t.perspective) return false;
    return t.contentAware ? session_->contentAwareInPlace() : session_->needsMaskedTransformPreview();
}

QRect CanvasWidget::contentAwareTarget() const
{
    const TransformState& t = tools_->transform;
    return QRectF(t.map(t.box.topLeft()), t.map(t.box.bottomRight())).normalized().toRect();
}

const QImage& CanvasWidget::contentAwareImage(QSize size)
{
    const TransformState& t = tools_->transform;
    const QString key = QStringLiteral("%1 %2 %3 %4 %5").arg(size.width()).arg(size.height()).arg(t.casAmount).arg(t.casProtect).arg(t.casSkin);
    if (key != casPreviewKey_) {
        clearContentAware();
        casPreviewKey_ = key;
        casPreview_ = session_->contentAwarePreview(size, static_cast<float>(t.casAmount / 100), t.casProtect, t.casSkin)(false);
        casSize_ = size;
        casRest_.start();
    }
    return casPreview_;
}

void CanvasWidget::clearContentAware()
{
    casRest_.stop();
    if (casStop_) *casStop_ = true;
    casStop_.reset();
    casPreview_ = QImage();
    casPreviewKey_.clear();
}

// Sur 256 pixels, les coutures ne passent pas où la validation les fera passer : une ligne droite se tord, un sujet change de
// place. PhotoCraft en reste là
void CanvasWidget::refineContentAware()
{
    const TransformState& t = tools_->transform;
    if (!isTransforming() || !t.contentAware || casPreviewKey_.isEmpty()) return;
    const auto image = std::make_shared<QImage>();
    const auto stop = casStop_ = std::make_shared<std::atomic<bool>>(false);
    auto* watcher = new QFutureWatcher<void>(this);
    connect(watcher, &QFutureWatcher<void>::finished, this, [this, watcher, image, stop] {
        watcher->deleteLater();
        if (casStop_ != stop || image->isNull()) return; // la boîte a changé
        casPreview_ = *image;
        maskedPreview_.contentAware.clear();
        update();
    });
    const auto job = std::make_shared<QPromise<void>>();
    watcher->setFuture(job->future());
    QThreadPool::globalInstance()->start(img::withColorSettings([image, stop, job, draw = session_->contentAwarePreview(casSize_, static_cast<float>(t.casAmount / 100), t.casProtect, t.casSkin)] {
        job->start();
        try {
            const img::ShareScope half(2); // l'autre moitié des cœurs reste au dessin
            const img::CancelScope until(stop.get());
            *image = draw(true);
        } catch (...) { // arrêté, ou pas assez de mémoire : l'aperçu réduit reste
        }
        job->finish();
    }));
}

const img::Document& CanvasWidget::displayDocument()
{
    if (const auto* preview = session_->layerDropPreview()) return *preview;
    if (frameDrag_.shown) return *frameDrag_.shown;
    const TransformState& t = tools_->transform;
    if (!previewsInPlace()) {
        clearTransformPreview();
        return familyPreview_.shown ? *familyPreview_.shown : session_->doc();
    }
    if (t.contentAware) {
        const QRect dst = contentAwareTarget();
        const img::Rgba8 background = session_->docColor(toRgba8(tools_->background));
        const QString key = QStringLiteral("%1 %2 %3 %4 %5 %6 %7 %8").arg(dst.x()).arg(dst.y()).arg(dst.width()).arg(dst.height()).arg(t.casAmount).arg(t.casProtect).arg(t.casSkin)
                                .arg(tools_->background.rgba());
        if (!maskedPreview_.shown || maskedPreview_.contentAware != key) {
            const QImage scaled = dst == session_->floatingRect() ? QImage() : contentAwareImage(dst.size());
            maskedPreview_.shown = std::make_unique<img::Document>(session_->contentAwareDocument(dst, scaled, background));
            maskedPreview_.contentAware = key;
            pyramid_.invalidate(pyramid_.extent(0));
        }
        return *maskedPreview_.shown;
    }
    showStoredWarp();
    const auto h = t.typeWarp ? std::optional(img::homographyOf(img::Affine::translation(t.typeShift().x(), t.typeShift().y()))) : t.docProjection();
    const auto carried = t.carriedWarp();
    const auto& grid = t.held ? carried : t.warp;
    if (!h || (t.held && !grid)) {
        clearTransformPreview();
        return session_->doc();
    }
    auto& p = maskedPreview_;
    const img::Resample method = previewMethod();
    if (!p.shown || p.matrix.m != h->m || p.method != method || p.warp != grid) {
        const std::unique_ptr<img::Document> was = std::move(p.shown);
        p.shown = std::make_unique<img::Document>(session_->maskedTransformPreview(*h, method, grid && !t.typeWarp ? &*grid : nullptr, tools_->imageInterpolation == img::Resample::Nearest));
        p.matrix = *h;
        p.method = method;
        p.warp = grid;
        // D'une position à la suivante, seule la place des calques qui bougent se recompose : vu de loin, un grand document
        // suit la souris (PhotoCraft #26781 y compose un fond réduit)
        std::vector<img::Document::EffectFrame> frames = p.shown->effectFrames();
        const auto moved = was && p.contentAware.isEmpty() ? session_->transformedArea(*was, *p.shown) : std::nullopt;
        pyramid_.invalidate(moved ? repaintedArea(*p.shown, frames, p.frames, *moved) : pyramid_.extent(0));
        p.frames = std::move(frames);
        p.contentAware.clear();
    }
    return *p.shown;
}

// preview : l'aperçu du prochain clic, dont les tuiles prennent la place de celles qu'elles ont copiées
static void appendTiles(CanvasWidget::Frame& f, img::Pyramid& pyramid, const img::Document& doc, int level, double scale, QPointF origin, QRectF visible,
                        const brushpreview::Result* preview = nullptr)
{
    const img::Rect extent = pyramid.extent(level);
    const QRectF inLevel((visible.topLeft() - origin) / scale, visible.size() / scale);
    const img::Rect wanted = toRect(inLevel.toAlignedRect()).intersected(extent);
    if (wanted.empty()) return;
    pyramid.prepare(doc, level, wanted);
    const auto previewed = [preview](const img::Pyramid::Slot& slot, int tx, int ty) -> const brushpreview::Tile* {
        if (!preview) return nullptr;
        const auto it = preview->tiles.find(img::tileKey(tx, ty));
        return it != preview->tiles.end() && it->second.base == slot.version ? &it->second : nullptr;
    };

    for (int ty = wanted.y / img::kTile; ty <= (wanted.bottom() - 1) / img::kTile; ++ty) {
        for (int tx = wanted.x / img::kTile; tx <= (wanted.right() - 1) / img::kTile; ++tx) {
            const img::Pyramid::Slot* slot = pyramid.slot(level, tx, ty);
            const brushpreview::Tile* const over = slot ? previewed(*slot, tx, ty) : nullptr;
            if (!slot || (!slot->tile && !over)) continue; // tuile transparente : le damier suffit
            const img::Rect part = img::Rect{tx * img::kTile, ty * img::kTile, img::kTile, img::kTile}.intersected(extent);
            f.tiles.push_back({over ? over->tile : slot->tile, (static_cast<uint64_t>(level) << 48) | (static_cast<uint64_t>(ty) << 24) | static_cast<uint64_t>(tx),
                               over ? over->version : slot->version, QRectF(0, 0, part.w, part.h),
                               QRectF(origin.x() + part.x * scale, origin.y() + part.y * scale, part.w * scale, part.h * scale)});
            CanvasWidget::TileQuad& q = f.tiles.back();
            for (int n = 0; n < 9; ++n) {
                const int nx = tx + n % 3 - 1, ny = ty + n / 3 - 1;
                const bool inside = nx >= 0 && ny >= 0 && nx * img::kTile < extent.right() && ny * img::kTile < extent.bottom();
                const img::Pyramid::Slot* side = n != 4 && inside ? pyramid.slot(level, nx, ny) : nullptr;
                // De la voisine, seul le bord commun compte : l'aperçu qui ne l'atteint pas ne refait pas cette texture
                const brushpreview::Tile* beside = side ? previewed(*side, nx, ny) : nullptr;
                if (beside && ((nx < tx && beside->part.right() < img::kTile) || (nx > tx && beside->part.x > 0) || (ny < ty && beside->part.bottom() < img::kTile) || (ny > ty && beside->part.y > 0)))
                    beside = nullptr;
                if (side && side->valid) {
                    q.around[static_cast<size_t>(n)] = beside ? beside->tile : side->tile;
                    q.known[static_cast<size_t>(n)] = true;
                }
                q.edges = q.edges * 1099511628211ull + (side && side->valid ? (beside ? beside->version : side->version) + 1 : 0);
            }
        }
    }
}

CanvasWidget::Frame CanvasWidget::frame(const QRect& exposed)
{
    Frame f;
    const bool drafts = draftsGesture();
    bool apart = false;
    if (apart_ ? (drafts ? !apart_->draft && !late_.isEmpty() : apart_->draft) : !late_.isEmpty() || (drafted_ && !drafts)) {
        if (composesApart()) apart = true;
        else finishPicture();
    }
    // Une fois les tuiles de cette image prêtes : ses fils ne disputent pas la machine à ceux de la fenêtre
    const auto start = qScopeGuard([&] {
        if (apart) composeApart();
    });
    const auto shownStroke = qScopeGuard([this] {
        if (drag_ != Drag::Paint) return;
        strokeUnshown_ = false;
        strokeShownNs_ = strokeClock_.nsecsElapsed();
    });
    const img::Document& doc = displayDocument();
    f.document = QRectF(offset_, QSizeF(doc.width() * zoom_, doc.height() * zoom_));
    // Avec la rotation de l'affichage, la partie visible est celle du rectangle exposé ramené d'avant la rotation
    const QRectF shown = !viewTransformed() ? QRectF(exposed) : viewRotation().inverted().mapRect(QRectF(exposed));

    // Aperçu du motif : une copie du document à chaque pas de sa taille, sur toute la partie visible
    std::vector<QPointF> origins{offset_};
    const double W = doc.width() * zoom_, H = doc.height() * zoom_;
    if (patternPreview_ && W >= 1 && H >= 1) {
        const int i0 = static_cast<int>(std::floor((shown.left() - offset_.x()) / W)), i1 = static_cast<int>(std::floor((shown.right() - offset_.x()) / W));
        const int j0 = static_cast<int>(std::floor((shown.top() - offset_.y()) / H)), j1 = static_cast<int>(std::floor((shown.bottom() - offset_.y()) / H));
        if (static_cast<long long>(i1 - i0 + 1) * (j1 - j0 + 1) <= 4096) {
            origins.clear();
            for (int j = j0; j <= j1; ++j)
                for (int i = i0; i <= i1; ++i) origins.push_back(offset_ + QPointF(i * W, j * H));
            f.document = QRectF(offset_ + QPointF(i0 * W, j0 * H), QSizeF((i1 - i0 + 1) * W, (j1 - j0 + 1) * H));
        }
    }
    if (f.document.intersected(shown).isEmpty()) return f;

    const auto live = session_->showLive(doc);
    // Le pinceau calcule le trait entier. Pour montrer le composite pendant le geste, rétablir
    // les composantes non ciblées et l'alpha comme à la validation, sans toucher au trait en cours.
    std::optional<img::Document> channels;
    if (drag_ == Drag::Paint && !session_->grayTarget() && !session_->allColorsTargeted() && doc.activeLayer()) {
        if (const auto* before = session_->history().currentLayer(doc.activeLayer()->uid)) {
            auto& layer = *channels.emplace(doc).activeLayer();
            if (!doc.color.format.plainRgb8()) img::settle(layer.pixels, &before->pixels, doc.color);
            img::keepChannels(layer, *before, session_->colorTarget(), doc.color);
        }
    }

    std::optional<img::Document> lone;
    const img::Document& drawn = alone(channels ? *channels : doc, lone);

    // Niveau de la pyramide le plus proche du zoom : il reste à l'agrandir de 0,5 à 1 fois (ou plus au niveau 0)
    refreshDisplay();
    // En pixels de l'écran, dont la densité compte : sinon un écran à 125 ou 200 % agrandit un cran trop réduit (PhotoCraft #8321)
    const double ratio = devicePixelRatioF();
    const int level = pyramid_.levelFor(zoom_ * ratio);
    const double scale = zoom_ * (1 << level), exact = scale * ratio;
    setSampling(f, exact);
    const std::shared_ptr<const brushpreview::Result> preview = &doc == &session_->doc() ? shownBrushPreview(level) : nullptr;
    for (const QPointF& origin : origins) {
        const QRectF visible = QRectF(origin, QSizeF(W, H)).intersected(shown);
        if (!visible.isEmpty()) appendTiles(f, pyramid_, drawn, level, scale, origin, visible, preview.get());
    }
    // Les tuiles montrées ont pris ce qu'elles devaient à l'image composée à part. Sans calque de filtre, c'est celle du
    // document : la lâcher maintenant évite de tout périmer au changement suivant
    if (std::exchange(apartReady_, false)) pyramid_.dropReady();
    return f;
}

// Nets à 100 % et dès 200 % ; une vue tournée ou en miroir ne tombe pas sur les pixels de l'écran, mais agrandie elle garde
// des pixels aux bords francs, comme le canevas de PhotoCraft
void CanvasWidget::setSampling(Frame& f, double exact) const
{
    const bool large = exact >= 2, turned = viewTransformed();
    f.smooth = !pixelArt_ && !large && (turned || std::abs(exact - 1) >= 1e-6);
    f.sharp = !pixelArt_ && large && turned;
}

double CanvasWidget::shadowAlpha(const QRectF& document, double x, double y)
{
    const QRectF box = document.translated(0, kShadowOffset);
    const double k = 0.70710678 / kShadowSigma;
    const auto g = [k](double v, double lo, double hi) { return 0.5 * (std::erf((v - lo) * k) - std::erf((v - hi) * k)); };
    return kShadowStrength * g(x, box.left(), box.right()) * g(y, box.top(), box.bottom());
}

// Ombre du document ou d'un plan de travail : une colonne et une ligne de profils, multipliées autour de l'image
void CanvasWidget::paintShadow(QPainter& p, const QRectF& document, const QRect& exposed)
{
    const double reach = CanvasWidget::kShadowReach;
    const QRect band = document.translated(0, CanvasWidget::kShadowOffset).adjusted(-reach, -reach, reach, reach).toAlignedRect().intersected(exposed);
    if (band.isEmpty()) return;
    const QRect inside = document.toAlignedRect().adjusted(1, 1, -1, -1); // caché par l'image
    if (inside.contains(band)) return;
    QImage img(band.size(), QImage::Format_ARGB32_Premultiplied);
    std::vector<double> gx(band.width()), gy(band.height());
    const QRectF box = document.translated(0, CanvasWidget::kShadowOffset);
    const double k = 0.70710678 / CanvasWidget::kShadowSigma;
    for (int i = 0; i < band.width(); ++i) {
        const double x = band.left() + i + 0.5;
        gx[i] = 0.5 * (std::erf((x - box.left()) * k) - std::erf((x - box.right()) * k));
    }
    for (int j = 0; j < band.height(); ++j) {
        const double y = band.top() + j + 0.5;
        gy[j] = 0.5 * (std::erf((y - box.top()) * k) - std::erf((y - box.bottom()) * k));
    }
    for (int j = 0; j < band.height(); ++j) {
        auto* row = reinterpret_cast<QRgb*>(img.scanLine(j));
        for (int i = 0; i < band.width(); ++i)
            row[i] = qRgba(0, 0, 0, static_cast<int>(CanvasWidget::kShadowStrength * gx[i] * gy[j] * 255 + 0.5));
    }
    p.drawImage(band.topLeft(), img);
}

void CanvasWidget::refreshChecker()
{
    refreshGl();
    update();
}

void CanvasWidget::refreshGl()
{
    if (gl_) gl_->update();
}

static void paintTiles(QPainter& p, const CanvasWidget::Frame& f)
{
    p.setRenderHint(QPainter::SmoothPixmapTransform, f.smooth);
    const QTransform to = p.deviceTransform(); // compte aussi la densité de l'écran
    const bool upright = to.type() <= QTransform::TxScale;
    const QTransform back = to.inverted();
    for (const CanvasWidget::TileQuad& q : f.tiles) {
        const QImage image(q.tile->px.data(), img::kTile, img::kTile, img::kTile * 4, QImage::Format_RGBA8888_Premultiplied);
        // Bords arrondis au pixel de l'écran : deux tuiles voisines se touchent sans trou ni recouvrement
        const QRectF at = upright ? to.mapRect(q.target) : q.target;
        const QRectF t(QPointF(std::round(at.left()), std::round(at.top())), QPointF(std::round(at.right()), std::round(at.bottom())));
        p.drawImage(upright ? back.mapRect(t) : t, image, q.source);
    }
}

// Mêle l'image (prémultipliée) au damier en lumière linéaire, comme les nuanceurs de la vue OpenGL (PhotoCraft #25999)
static void mixOverChecker(QImage& under, const QImage& over)
{
    static const auto decode = [] {
        std::array<float, 256> t{};
        for (size_t v = 0; v < t.size(); ++v) t[v] = img::srgbToLinear(static_cast<float>(v) / 255);
        return t;
    }();
    static const auto encode = [] {
        std::array<uint8_t, 65536> t{};
        for (size_t v = 0; v < t.size(); ++v) t[v] = static_cast<uint8_t>(std::lround(std::clamp(img::linearToSrgb(static_cast<float>(v) / 65535), 0.f, 1.f) * 255));
        return t;
    }();
    for (int y = 0; y < under.height(); ++y) {
        auto* to = reinterpret_cast<QRgb*>(under.scanLine(y));
        const auto* from = reinterpret_cast<const QRgb*>(over.constScanLine(y));
        for (int x = 0; x < under.width(); ++x) {
            const int a = qAlpha(from[x]);
            if (a == 0) continue;
            if (a == 255 || qAlpha(to[x]) != 255) {
                to[x] = from[x];
                continue;
            }
            const QRgb c = qUnpremultiply(from[x]);
            const float k = static_cast<float>(a) / 255;
            const auto mix = [&](int o, int u) {
                return static_cast<int>(encode[static_cast<size_t>(std::lround((decode[static_cast<size_t>(o)] * k + decode[static_cast<size_t>(u)] * (1 - k)) * 65535))]);
            };
            to[x] = qRgb(mix(qRed(c), qRed(to[x])), mix(qGreen(c), qGreen(to[x])), mix(qBlue(c), qBlue(to[x])));
        }
    }
}

// En pixels de l'écran : le damier et l'image à part, puis leur mélange
void paintOverChecker(QPainter& p, const QRectF& visible, QPointF origin, const std::function<void(QPainter&)>& paint)
{
    const QTransform to = p.deviceTransform(); // compte aussi la densité de l'écran
    // Sans la vue ni la transformation du peintre. La densité est celle de l'image peinte, que p.device() ne dit pas quand un widget
    // se dessine ailleurs (render)
    QTransform view;
    if (p.viewTransformEnabled()) {
        const QRectF from = p.window(), at = p.viewport();
        const double sx = at.width() / from.width(), sy = at.height() / from.height();
        view = QTransform(sx, 0, 0, sy, at.x() - from.x() * sx, at.y() - from.y() * sy);
    }
    const QTransform base = (p.worldTransform() * view).inverted() * to;
    const QRect area = to.mapRect(visible).toAlignedRect();
    QImage under(area.size(), QImage::Format_ARGB32_Premultiplied), over(under.size(), under.format());
    for (QImage* image : {&under, &over}) {
        image->fill(Qt::transparent);
        QPainter q(image);
        q.setRenderHints(p.renderHints());
        q.setTransform(to * QTransform::fromTranslate(-area.x(), -area.y()));
        if (image == &under) {
            q.setBrushOrigin(origin);
            q.fillRect(visible, checkerBrush());
        } else {
            q.setClipRect(visible);
            paint(q);
        }
    }
    mixOverChecker(under, over);
    p.save();
    p.setViewTransformEnabled(false);
    p.setTransform(base.inverted());
    p.setRenderHint(QPainter::SmoothPixmapTransform, false);
    p.drawImage(area.topLeft(), under);
    p.restore();
}

// Le canevas et le voile du masque de texte partagent les mêmes tuiles et le même damier.
void CanvasWidget::paintPicture(QPainter& p, const Frame& f, const QRect& shown)
{
    const QRectF visible = f.document.intersected(shown);
    const auto clear = [](const TileQuad& q) {
        const auto& px = q.tile->px;
        for (size_t i = 3; i < px.size(); i += 4)
            if (px[i] != 255) return true;
        return false;
    };
    if (!visible.isEmpty() && std::ranges::any_of(f.tiles, clear)) {
        paintOverChecker(p, visible, f.document.topLeft(), [&f](QPainter& q) { paintTiles(q, f); });
    } else if (!visible.isEmpty()) {
        // Damier de transparence, aligné sur le document
        p.setBrushOrigin(f.document.topLeft());
        p.fillRect(visible, checkerBrush());
        paintTiles(p, f);
    }
}

std::unique_ptr<CanvasWidget::OtherPicture> CanvasWidget::otherPicture(img::Document document)
{
    refreshDisplay();
    auto other = std::make_unique<OtherPicture>();
    other->document = std::move(document);
    other->tiles.reset(other->document.width(), other->document.height());
    other->tiles.setSampled(pixelArt_);
    if (filtered_ || clippingPreview_ != img::ClippingPreview::None) setTilesFilter(other->tiles);
    return other;
}

void CanvasWidget::paintPictureAt(QPainter& p, QPointF origin, double scale, const QRect& shown, OtherPicture* other)
{
    if (!other) finishPicture();
    const img::Document& doc = other ? other->document : displayDocument();
    const auto live = session_->showLive(doc);
    refreshDisplay();
    img::Pyramid& tiles = other ? other->tiles : pyramid_;
    const double ratio = p.device()->devicePixelRatioF();
    const int level = tiles.levelFor(scale * ratio);
    const double levelScale = scale * (1 << level), exact = levelScale * ratio;
    Frame f;
    f.document = QRectF(origin, QSizeF(doc.width() * scale, doc.height() * scale));
    f.smooth = !pixelArt_ && !(std::abs(exact - 1) < 1e-6 || exact >= 2);
    const QRectF visible = f.document.intersected(shown);
    if (visible.isEmpty()) return;
    std::optional<img::Document> lone;
    appendTiles(f, tiles, other ? doc : alone(doc, lone), level, levelScale, origin, visible);
    p.save();
    p.setClipRect(visible, Qt::IntersectClip);
    paintPicture(p, f, shown);
    p.restore();
}

void CanvasWidget::paintEvent(QPaintEvent* e)
{
    if (gl_) return; // la vue OpenGL recouvre tout et dessine elle-même
    const Painted painted(*this);
    QPainter p(this);
    const QRect exposed = e->rect();
    p.fillRect(exposed, pasteboard_);

    const Frame f = frame(exposed);
    p.save();
    p.setTransform(viewRotation());
    const QRect shown = !viewTransformed() ? exposed : viewRotation().inverted().mapRect(QRectF(exposed)).toAlignedRect();
    if (!f.document.isEmpty() && showsShadow()) paintShadow(p, f.document, shown);
    paintPicture(p, f, shown);
    p.restore();
    paintOverlay(p, exposed, f);
}

// Les bords de l'image s'arrondissent au pixel de l'écran, comme ses tuiles : la ligne ne couvre jamais ses pixels
void CanvasWidget::paintBorderLine(QPainter& p, const QRectF& document) const
{
    const double ratio = devicePixelRatioF(), one = 1 / ratio;
    const auto edge = [ratio](double v) { return std::round(v * ratio) / ratio; };
    const QRectF in(QPointF(edge(document.left()), edge(document.top())), QPointF(edge(document.right()), edge(document.bottom())));
    const QRectF out = in.adjusted(-one, -one, one, one);
    p.fillRect(QRectF(out.topLeft(), QSizeF(out.width(), one)), Qt::black);
    p.fillRect(QRectF(QPointF(out.left(), in.bottom()), QSizeF(out.width(), one)), Qt::black);
    p.fillRect(QRectF(QPointF(out.left(), in.top()), QSizeF(one, in.height())), Qt::black);
    p.fillRect(QRectF(in.topRight(), QSizeF(one, in.height())), Qt::black);
}

void CanvasWidget::paintOverlay(QPainter& p, const QRect& exposed, const Frame& picture)
{
    {
        // Au point exact du pointeur, celui des événements : la peinture déplace l'image d'une fraction de pixel
        const QScopedValueRollback exact(offset_, exactOffset_.value_or(offset_));
        syncBrushPointer(lastPos_); // un réglage, le zoom ou l'image sous le pointeur a pu changer
        syncBrushPreview(false);
    }
    paintCompare(p);
    if (!viewTransformed()) {
        paintOverlayUnrotated(p, exposed, picture);
    } else {
        p.save();
        p.setTransform(viewRotation(), true);
        paintOverlayUnrotated(p, viewRotation().inverted().mapRect(QRectF(exposed)).toAlignedRect(), picture);
        p.restore();
    }
    paintRulers(p); // ici, pour la vue OpenGL aussi
    paintSamplingRing(p);
}

// Incrustation (panneau Source de duplication) : la source transformée, placée comme le prochain trait la dupliquera,
// à l'opacité et dans le mode choisis, dans la forme (« Ecrêté ») ou sur toute la vue ; « Masquer automatiquement »
// la cache pendant le trait
bool CanvasWidget::cloneOverlayHeld() const
{
    return tools_->tool == Tool::CloneStamp && drag_ != Drag::Paint && !tools_->clone.overlay.show && !tools_->clone.overlay.autoHide &&
           (mods_ & (Qt::AltModifier | Qt::ShiftModifier | Qt::ControlModifier)) == (Qt::AltModifier | Qt::ShiftModifier);
}

void CanvasWidget::paintCloneOverlay(QPainter& p)
{
    const bool healing = tools_->tool == Tool::Healing;
    if ((tools_->tool != Tool::CloneStamp && !healing) || (healing && tools_->heal.usePattern)) return;
    const CloneSettings& c = tools_->clone;
    const CloneOverlay& o = c.overlay;
    const CloneSlot& slot = c.slot();
    auto* src = qobject_cast<Session*>(slot.owner.data());
    if ((!o.show && !cloneOverlayHeld()) || !slot.source || !src || !hover_ || spaceDown_ || drag_ == Drag::Pan) return;
    const bool painting = drag_ == Drag::Paint;
    if (painting && o.autoHide) return;
    if (!painting && drag_ != Drag::None) return;
    // L'aperçu du clic montre la même chose, en exact
    if (!painting && o.clipped && o.opacity == 100 && o.blend == 0 && !o.invert && shownBrushPreview(pyramid_.levelFor(zoom_ * devicePixelRatioF()))) return;
    const CloneSample sample = healing ? tools_->heal.sample : c.sample;
    const bool ignore = healing ? tools_->heal.ignoreAdjustments : c.ignoreAdjustments;
    const QString key = QStringLiteral("%1/%2/%3/%4/%5/%6/%7/%8/%9")
                            .arg(quintptr(src))
                            .arg(int(sample))
                            .arg(ignore)
                            .arg(src->history().index())
                            .arg(src->history().count())
                            .arg(src->doc().activeOrNone())
                            .arg(src->alphaTarget())
                            .arg(src->editingMask())
                            .arg(src->editingFilterMask());
    if (cloneOverlaySource_ != src) {
        disconnect(cloneOverlayChanges_);
        cloneOverlaySource_ = src;
        cloneOverlayKey_.clear();
        // L’historique ne change qu’au relâchement. Suivre aussi les pixels pendant le trait,
        // y compris si le prélèvement se fait dans un autre document.
        cloneOverlayChanges_ = connect(src, &Session::pixelsChanged, this, [this](QRect r) {
            cloneOverlayDirty_ |= r;
            if (hover_ && (tools_->tool == Tool::CloneStamp || tools_->tool == Tool::Healing) && (tools_->clone.overlay.show || cloneOverlayHeld())) update();
        });
    }
    const QRect bounds = src->docRect();
    const bool rebuild = key != cloneOverlayKey_ || cloneOverlay_.size() != bounds.size();
    QRect dirty = rebuild ? bounds : cloneOverlayDirty_.intersected(bounds);
    if (!dirty.isEmpty()) {
        diagnostics::record("clone.preview.begin", session_, tools_);
        const bool current = sample == CloneSample::Current;
        const img::Plane* plane = current ? src->paintTarget() : nullptr;
        const auto doc = current ? std::nullopt : cloneComposite(src, sample, ignore);
        if (!plane && !doc) {
            diagnostics::record("clone.preview.unavailable", session_, tools_);
            cloneOverlay_ = {};
            cloneOverlayKey_ = key;
            return;
        }
        if (cloneOverlay_.size() != bounds.size()) cloneOverlay_ = QImage(bounds.size(), QImage::Format_RGBA8888_Premultiplied);
        if (cloneOverlay_.isNull()) return;
        if (doc) {
            // Les styles et les filtres peuvent dépasser la zone signalée par le pinceau.
            const int m = doc->styleMargin();
            dirty = doc->filterMargin() >= 0 ? bounds : dirty.adjusted(-m, -m, m, m).intersected(bounds);
            doc->composite(toRect(dirty), cloneOverlay_.scanLine(dirty.top()) + 4 * dirty.left(), cloneOverlay_.bytesPerLine());
        } else {
            for (int y = dirty.top(); y <= dirty.bottom(); ++y) {
                auto* line = reinterpret_cast<img::Rgba8*>(cloneOverlay_.scanLine(y));
                for (int x = dirty.left(); x <= dirty.right(); ++x) line[x] = plane->pixelAt(x, y);
            }
        }
        cloneOverlayDirty_ = {};
        cloneOverlayKey_ = key;
        diagnostics::record("clone.preview.ready", session_, tools_);
    }
    if (cloneOverlay_.isNull()) return;
    // Ancre du prochain trait : le décalage aligné gardé, sinon le pointeur
    const QPointF pointer = toDoc(lastPos_);
    const std::optional<QPointF>& kept = healing ? tools_->heal.offset : slot.offset;
    const bool aligned = healing ? tools_->heal.aligned : c.aligned;
    const QPointF anchor = painting && cloneOffset_ ? *slot.source + *cloneOffset_ : aligned && kept ? *slot.source + *kept : pointer;
    // Source → document : l'inverse de la matrice de lecture (échelle puis rotation)
    const std::array<double, 4> m = slot.matrix();
    const double det = m[0] * m[3] - m[1] * m[2];
    const double f[4] = {m[3] / det, -m[1] / det, -m[2] / det, m[0] / det};
    const QTransform toDocument(f[0], f[2], f[1], f[3], anchor.x() - (f[0] * slot.source->x() + f[1] * slot.source->y()),
                                anchor.y() - (f[2] * slot.source->x() + f[3] * slot.source->y()));
    const QTransform toView = toDocument * QTransform(zoom_, 0, 0, zoom_, offset_.x(), offset_.y());
    QImage image = displayed(cloneOverlay_);
    if (o.invert) image.invertPixels(QImage::InvertRgb);
    static constexpr QPainter::CompositionMode modes[] = {QPainter::CompositionMode_SourceOver, QPainter::CompositionMode_Darken,
                                                          QPainter::CompositionMode_Lighten, QPainter::CompositionMode_Difference};
    p.save();
    if (o.clipped) {
        // « Ecrêté » : la source à travers la pointe, dont le bord doux et la forme se voient, quels que soient l'opacité
        // et le flux de l'outil (PhotoCraft, clone_dab_coverage, 4f05b54db8)
        img::BrushSettings tip = tools_->activeBrush();
        tip.opacity = tip.flow = 1;
        tip.mode = img::BlendMode::Normal;
        tip.pressureSize = tip.pressureFlow = tip.pressureOpacity = tip.buildUp = tip.noise = tip.wetEdges = false;
        tip.shapeDynamics.enabled = tip.scattering.enabled = tip.transfer.enabled = tip.colorDynamics.enabled = false;
        tip.texture.enabled = tip.dualBrush.enabled = tip.pose.enabled = false;
        const QPointF at = toDoc(lastPos_);
        const int half = static_cast<int>(std::ceil(tip.size)) + 2;
        const int left = static_cast<int>(std::floor(at.x())) - half, top = static_cast<int>(std::floor(at.y())) - half;
        const QRect seen = QRectF(toDoc({0, 0}), toDoc(QPointF(width(), height()))).normalized().toAlignedRect();
        const QRect tipArea = QRect(left, top, 2 * half + 1, 2 * half + 1);
        const QRect area = patternPreview_ ? (viewTransformed() ? tipArea : tipArea.intersected(seen)) : tipArea.intersected(viewTransformed() ? session_->docRect() : seen.intersected(session_->docRect()));
        if (!area.isEmpty()) {
            img::Plane dab;
            img::BrushStroke(dab, tip, {255, 255, 255, 255}, false, {area.x(), area.y(), area.width(), area.height()})
                .begin(static_cast<float>(at.x()), static_cast<float>(at.y()), 1);
            QImage shown(area.size(), QImage::Format_ARGB32_Premultiplied), cover(area.size(), QImage::Format_ARGB32_Premultiplied);
            shown.fill(Qt::transparent);
            for (int y = 0; y < area.height(); ++y) {
                auto* line = reinterpret_cast<QRgb*>(cover.scanLine(y));
                for (int x = 0; x < area.width(); ++x) line[x] = qRgba(0, 0, 0, dab.pixels.pixel(area.x() + x, area.y() + y).a);
            }
            QPainter q(&shown);
            q.setRenderHint(QPainter::SmoothPixmapTransform, !slot.identity());
            q.setTransform(toDocument * QTransform::fromTranslate(-area.x(), -area.y()));
            if (patternPreview_) q.fillRect(q.transform().inverted().mapRect(QRectF(shown.rect())), QBrush(image)); // répétée (#8883)
            else q.drawImage(QPointF(0, 0), image);
            q.resetTransform();
            q.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            q.drawImage(QPointF(0, 0), cover);
            q.end();
            p.setOpacity(o.opacity / 100.0);
            p.setCompositionMode(modes[std::clamp(o.blend, 0, 3)]);
            p.setRenderHint(QPainter::SmoothPixmapTransform, !fullPixels());
            p.drawImage(QRectF(fromDoc(area.topLeft()), QSizeF(area.size()) * zoom_), shown);
        }
        p.restore();
        return;
    }
    p.setOpacity(o.opacity / 100.0);
    p.setCompositionMode(modes[std::clamp(o.blend, 0, 3)]);
    p.setRenderHint(QPainter::SmoothPixmapTransform, !fullPixels() || !slot.identity());
    p.setTransform(toView, true);
    p.drawImage(QPointF(0, 0), image);
    p.restore();
}

void CanvasWidget::setEditBox(std::optional<QRectF> box, std::function<void(QRectF)> changed)
{
    editBox_ = box;
    editBoxChanged_ = std::move(changed);
    if (drag_ == Drag::EditBox) drag_ = Drag::None;
    if (!box) updateCursorShape();
    update();
}

int CanvasWidget::editBoxPart(QRectF box, QPointF at, double reach)
{
    const double x0 = box.left(), y0 = box.top(), x1 = box.right(), y1 = box.bottom(), x = at.x(), y = at.y();
    const auto near = [&](double v, double edge) { return std::abs(v - edge) <= reach; };
    const auto within = [&](double v, double a, double b) { return v >= a - reach && v <= b + reach; };
    const bool left = near(x, x0), right = near(x, x1), top = near(y, y0), bottom = near(y, y1);
    if (left && top) return 6;
    if (right && top) return 7;
    if (left && bottom) return 8;
    if (right && bottom) return 9;
    if (within(y, y0, y1) && left) return 2;
    if (within(y, y0, y1) && right) return 3;
    if (within(x, x0, x1) && top) return 4;
    if (within(x, x0, x1) && bottom) return 5;
    return x > x0 && x < x1 && y > y0 && y < y1 ? 1 : 0;
}

QRectF CanvasWidget::editBoxDragged(QRectF from, int part, QPointF by)
{
    // Le coin ou le côté opposé reste ; un côté tiré au-delà de l'autre s'arrête à kEditBoxMinSide (pas de retournement)
    const double dx = std::round(by.x()), dy = std::round(by.y());
    if (part == 1) return from.translated(dx, dy);
    const bool l = part == 2 || part == 6 || part == 8, r = part == 3 || part == 7 || part == 9;
    const bool t = part == 4 || part == 6 || part == 7, b = part == 5 || part == 8 || part == 9;
    double x0 = from.left(), y0 = from.top(), x1 = from.right(), y1 = from.bottom();
    if (l) x0 = std::min(x0 + dx, x1 - kEditBoxMinSide);
    if (r) x1 = std::max(x1 + dx, x0 + kEditBoxMinSide);
    if (t) y0 = std::min(y0 + dy, y1 - kEditBoxMinSide);
    if (b) y1 = std::max(y1 + dy, y0 + kEditBoxMinSide);
    return QRectF(QPointF(x0, y0), QPointF(x1, y1));
}

void CanvasWidget::paintEditBox(QPainter& p)
{
    if (!editBox_) return;
    p.save();
    const QRectF box(fromDoc(editBox_->topLeft()), fromDoc(editBox_->bottomRight()));
    // Le voile autour de la boîte
    QPainterPath veil;
    veil.addRect(QRectF(rect()).united(box.adjusted(-1, -1, 1, 1)));
    veil.addRect(box);
    veil.setFillRule(Qt::OddEvenFill);
    p.fillPath(veil, QColor(0, 0, 0, 110));
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(0, 0, 0, 160), 3));
    p.drawRect(box);
    p.setPen(QPen(Qt::white, 1));
    p.drawRect(box);
    if (editBox_->width() > kEditBoxMinSide && editBox_->height() > kEditBoxMinSide) {
        constexpr double kHandle = 10;
        const QPointF tl = box.topLeft(), tr = box.topRight(), br = box.bottomRight(), bl = box.bottomLeft();
        const auto toward = [](QPointF from, QPointF to) {
            const QPointF d = to - from;
            const double len = std::hypot(d.x(), d.y());
            return len > 0 ? from + d / len * kHandle : from;
        };
        std::vector<QPolygonF> handles;
        for (const auto& [corner, along, across] : {std::tuple{tl, tr, bl}, std::tuple{tr, br, tl}, std::tuple{br, bl, tr}, std::tuple{bl, tl, br}})
            handles.push_back(QPolygonF{toward(corner, along), corner, toward(corner, across)});
        for (const auto& [a, b] : {std::pair{tl, tr}, std::pair{tr, br}, std::pair{br, bl}, std::pair{bl, tl}}) {
            const QPointF mid = (a + b) / 2, d = toward(a, b) - a;
            handles.push_back(QPolygonF{mid - d / 2, mid + d / 2});
        }
        for (const auto& [color, width] : {std::pair{QColor(0, 0, 0, 160), 4.0}, std::pair{QColor(Qt::white), 2.0}}) {
            p.setPen(QPen(color, width, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
            for (const QPolygonF& h : handles) p.drawPolyline(h);
        }
    }
    p.restore();
}

static bool selectionBrushSubtracts(const ToolState& tools, const img::Document& doc, Qt::KeyboardModifiers mods)
{
    return (tools.selectionBrush.subtract && doc.hasSelection()) != bool(mods & Qt::AltModifier);
}

void CanvasWidget::setSelectionPreview(const QImage& overlay)
{
    if (overlay.isNull() && selectionPreview_.isNull()) return;
    selectionPreview_ = overlay;
    update();
}

void CanvasWidget::paintOverlayUnrotated(QPainter& p, const QRect& exposed, const Frame& picture)
{
    gridPicture_ = &picture;
    const auto done = qScopeGuard([this] { gridPicture_ = nullptr; });
    paintArtboardPasteboard(p, exposed);
    if (border_ == Border::Line && !picture.document.isEmpty() && !hasArtboardPasteboard()) paintBorderLine(p, picture.document);
    if (isTransforming()) {
        paintTransform(p);
        // Une forme ou un groupe se transforme en entier. La sélection de pixels reste sur place.
        if (!session_->transformingSelection() && session_->doc().hasSelection()) paintSelection(p, exposed);
        return;
    }
    if (camBox_) {
        paintContentMoveBox(p); // le contour suit la boîte de Transformer en cas de dépôt
        return;
    }
    bool ants = false; // les pointillés passent au-dessus de la grille et des repères (PhotoCraft #10671)
    if (selectionPreview_.isNull()) {
        paintObjectFinder(p);
        if (drag_ == Drag::Patch && !contentMoveDrag_.isNull() && !patchOffset_.isNull()) {
            // Le déplacement est provisoire. Ne pas modifier le calque avant le dépôt.
            const auto& doc = session_->doc();
            const QPointF origin(contentMoveOrigin_ + patchOffset_);
            p.save();
            p.setClipRect(QRectF(offset_, QSizeF(doc.width() * zoom_, doc.height() * zoom_)), Qt::IntersectClip);
            p.setRenderHint(QPainter::SmoothPixmapTransform, !fullPixels());
            p.drawImage(QRectF(fromDoc(origin), QSizeF(contentMoveDrag_.size()) * zoom_), displayed(contentMoveDrag_));
            p.restore();
        }
        // Le cadre d'une sélection ou un recadrage en attente cache les pointillés, sauf en mode classique (PhotoCraft #27222)
        ants = tools_->crop.classic || cropHidden() || !(cropPending() || cropFromSelection());
    } else {
        const auto& doc = session_->doc();
        p.save();
        p.setRenderHint(QPainter::SmoothPixmapTransform, selectionPreview_.width() < doc.width() || !fullPixels());
        p.drawImage(QRectF(offset_, QSizeF(doc.width() * zoom_, doc.height() * zoom_)), selectionPreview_);
        p.restore();
    }
    paintEditBox(p);
    if (tools_->tool == Tool::Gradient) paintLiveGradient(p);
    if (tools_->tool == Tool::Crop && currentView_ && !cropHidden()) paintCrop(p); // le document actif seul (PhotoCraft #18368)
    if (tools_->tool == Tool::PerspectiveCrop) paintPerspective(p);

    if (drag_ == Drag::Quick && path_.size() > 0) {
        // Trace de la Sélection rapide : la forme promenée, en clair
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath trail;
        trail.moveTo(fromDoc(path_.front()));
        for (const QPointF& d : path_) trail.lineTo(fromDoc(d));
        p.setPen(QPen(QColor(255, 255, 255, 70), std::max(2.0, tools_->quick.brush.size * zoom_), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(trail);
    }
    paintCloneOverlay(p);
    paintRemove(p);
    if (const auto line = linePreview()) {
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor(0, 0, 0, 160), 3));
        p.drawLine(*line);
        p.setPen(QPen(QColor(255, 255, 255, 220), 1));
        p.drawLine(*line);
        // Sans pointe au pointeur (curseur Standard, ou Précis que Verr. maj ne change pas en pointe), l'aperçu montre
        // aussi l'empreinte de la forme : un disque de sa taille, un carré pour le Carré de la Gomme (PhotoCraft #16830)
        const bool eraser = tools_->tool == Tool::Eraser;
        const bool block = eraser && tools_->eraserMode == EraserMode::Block;
        const bool pixels = block || tools_->tool == Tool::Pencil || (eraser && tools_->eraserMode == EraserMode::Pencil);
        const int cursor = extras_.prefs.paintingCursor;
        if (cursor == static_cast<int>(img::PaintingCursor::Standard) ||
            (cursor == static_cast<int>(img::PaintingCursor::Precise) && !(CapsLock::instance().on() && !pixels))) {
            const double r = block ? 8.0 : std::max(0.5, tools_->strokeBrush().size * zoom_ / 2);
            const QRectF cell(lastPos_.x() - r, lastPos_.y() - r, 2 * r, 2 * r);
            p.setBrush(Qt::NoBrush);
            for (const QPen& pen : {QPen(QColor(0, 0, 0, 160), 3), QPen(QColor(255, 255, 255, 220), 1)}) {
                p.setPen(pen);
                if (block) p.drawRect(cell);
                else p.drawEllipse(cell);
            }
        }
        p.restore();
    }
    if (birdsEye_ && birdsEye_->zoom > zoom_) { // le cadre de la vue d'avant
        const QSizeF size = QSizeF(this->size()) * (zoom_ / birdsEye_->zoom);
        p.save();
        p.setBrush(Qt::NoBrush);
        for (const QColor& ink : {QColor(Qt::white), QColor(Qt::black)}) {
            QPen pen(ink, 0);
            if (ink == QColor(Qt::black)) pen.setDashPattern({4, 4});
            p.setPen(pen);
            p.drawRect(QRectF(birdsEye_->center - QPointF(size.width() / 2, size.height() / 2), size));
        }
        p.restore();
    }
    if (drag_ == Drag::BrushResize) paintBrushResize(p);
    else if (hover_ && brushPointer_ && ringPainted_ && showsBrush() && drag_ != Drag::Pan && !spaceDown_) {
        paintBrushRing(p, ringKey_, lastPos_); // tenu à jour au début de ce passage
    }
    if (hover_ && brushPointer_ && !footprint_.isEmpty() && showsBrush() && drag_ != Drag::Pan && !spaceDown_) paintFootprint(p);
    if (const std::optional<img::Symmetry> symmetry = tools_->symmetryTool() && !session_->transformingSymmetry() && !session_->symmetryHidden() ? activeSymmetry() : std::nullopt) {
        // Les axes de la symétrie, coupés au document, comme le tracé de symétrie de Photoshop
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        const img::Document& doc = session_->doc();
        for (const auto& sg : symmetry->segments(doc.width(), doc.height())) {
            const QLineF line(fromDoc({sg[0], sg[1]}), fromDoc({sg[2], sg[3]}));
            p.setPen(QPen(QColor(0, 0, 0, 120), 3));
            p.drawLine(line);
            p.setPen(QPen(QColor(90, 160, 255), 1));
            p.drawLine(line);
        }
        p.restore();
    }
    if (smoother_ && drag_ == Drag::Paint) {
        // Lissage : la corde entre le pinceau et le pointeur, si la préférence la montre ; en Corde tendue, le cercle de sa
        // longueur autour du pinceau, toujours (PhotoCraft #16828 et #21276)
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(extras_.prefs.brushLeashColor, 1));
        if (const auto str = smoother_->smoother().string(); str && extras_.prefs.showBrushLeash)
            p.drawLine(fromDoc({str->first.x, str->first.y}), fromDoc({str->second.x, str->second.y}));
        if (const auto ring = smoother_->smoother().pulledString()) {
            const double r = ring->second * zoom_;
            p.drawEllipse(fromDoc({ring->first.x, ring->first.y}), r, r);
        }
        p.restore();
    }
    if (ruler_ && extras_.samplers) paintRuler(p); // sous tous les outils (PhotoCraft #11987)
    paintSamplers(p);
    paintPaths(p);
    paintTextPath(p);
    paintShapeBox(p);
    paintTextEdit(p, exposed, picture);
    if (drag_ == Drag::Zoom && zoomGesture_ == ZoomGesture::Marquee && !zoomOutGesture_) {
        p.save();
        p.setPen(QPen(Qt::black, 1, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(fromDoc(zoomStartDoc_), fromDoc(zoomEndDoc_)).normalized());
        p.restore();
    }
    if (drag_ == Drag::RedEye && QLineF(fromDoc(objStart_), fromDoc(objEnd_)).length() >= 3) {
        p.save();
        p.setPen(QPen(Qt::black, 1, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(fromDoc(objStart_), fromDoc(objEnd_)).normalized());
        p.restore();
    }
    if (drag_ == Drag::AdjustObject && std::abs(objEnd_.x() - objStart_.x()) >= 2 && std::abs(objEnd_.y() - objStart_.y()) >= 2) {
        // « Choisir un objet » du Pinceau de réglage : le rectangle en pointillés
        p.save();
        p.setPen(QPen(Qt::black, 1, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(fromDoc(objStart_), fromDoc(objEnd_)).normalized());
        p.restore();
    }
    if (drag_ == Drag::PathMarquee || drag_ == Drag::LayerMarquee) { // le rectangle qui choisit des points, ou des calques
        p.save();
        p.setPen(QPen(Qt::black, 1, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(fromDoc(pressDoc_), fromDoc(currentDoc_)).normalized());
        p.restore();
    }
    if (drag_ == Drag::ObjectSelect) {
        // Forme de la Sélection d'objet en cours : rectangle ou lasso en pointillés
        p.save();
        p.setPen(QPen(Qt::black, 1, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        if (tools_->object.lasso) {
            QPolygonF poly;
            for (const QPointF& q : objPoints_) poly << fromDoc(q);
            p.drawPolyline(poly);
        } else {
            p.drawRect(QRectF(fromDoc(objStart_), fromDoc(objEnd_)).normalized());
        }
        p.restore();
    }
    paintCounts(p);
    paintGrid(p, exposed);
    paintTileBounds(p); // au-dessus de la grille (PhotoCraft)
    paintSlices(p);
    paintGuides(p);
    if (ants) paintSelection(p, exposed);
    paintSmartGuides(p);
    paintMoveControls(p);
    if (!hoverOutline_.isEmpty() && drag_ == Drag::None) {
        p.save();
        // Limites du calque au survol (PhotoCraft #18994) : un trait de 1 px, dans la couleur de ligne, sans halo,
        // sur la première et la dernière rangée et colonne de pixels du calque ; rien ne déborde du calque
        p.setBrush(Qt::NoBrush);
        p.setRenderHint(QPainter::Antialiasing, false);
        const QPointF a = fromDoc(hoverOutline_.topLeft()), b = fromDoc(hoverOutline_.topLeft() + QPoint(hoverOutline_.width(), hoverOutline_.height()));
        const QRectF r(QPointF(std::round(a.x()) + 0.5, std::round(a.y()) + 0.5), QPointF(std::round(b.x()) - 0.5, std::round(b.y()) - 0.5));
        p.setPen(QPen(extras_.prefs.hoverLineColor, 1)); // Couleur de ligne des préférences ; la largeur reste 1 px
        p.drawRect(r);
        p.restore();
    }
    paintNotes(p);
    if (cloneOffset_ && drag_ == Drag::Paint) {
        // Point source du Tampon : une croix, au même décalage que le trait
        const QPointF c = fromDoc(toDoc(lastPos_) - *cloneOffset_);
        p.setRenderHint(QPainter::Antialiasing, false);
        for (const auto& [color, width] : {std::pair{QColor(0, 0, 0, 160), 3}, std::pair{QColor(255, 255, 255, 220), 1}}) {
            p.setPen(QPen(color, width));
            p.drawLine(c + QPointF(-7, 0), c + QPointF(7, 0));
            p.drawLine(c + QPointF(0, -7), c + QPointF(0, 7));
        }
    }
}

void CanvasWidget::addSelectionDab(QPointF point, bool endpoint)
{
    path_.push_back(point);
    const auto r = selectBrushStroke_->add({static_cast<float>(point.x()), static_cast<float>(point.y())}, endpoint);
    if (!r.empty()) {
        const QRectF area(fromDoc({double(r.x), double(r.y)}), QSizeF(r.w * zoom_, r.h * zoom_));
        update(area.toAlignedRect().adjusted(-2, -2, 2, 2));
    }
}

// Le Pinceau de sélection affiche le masque, y compris pendant le geste (PhotoCraft #16849 et #20340).
void CanvasWidget::paintSelectionTint(QPainter& p, const QRect& exposed)
{
    const img::Mask& mask = selectBrushStroke_ ? selectBrushStroke_->preview() : session_->doc().selection();
    if (mask.empty()) return;
    const QRectF viewport(toDoc(exposed.topLeft()), QSizeF(exposed.size()) / zoom_);
    const QRect visible = viewport.toAlignedRect().intersected(session_->docRect()).intersected(toQRect(mask.extent()));
    if (visible.isEmpty()) return;
    const auto& settings = tools_->selectionBrush;
    const auto rgb = settings.colors[static_cast<size_t>(settings.overlayColor)];
    std::array<QRgb, 256> tint;
    for (int v = 0; v < 256; ++v)
        tint[static_cast<size_t>(v)] = qPremultiply(qRgba(qRed(rgb), qGreen(rgb), qBlue(rgb), (v * 140 + 127) / 255));
    p.save();
    p.setClipRect(exposed, Qt::IntersectClip);
    p.setRenderHint(QPainter::SmoothPixmapTransform, !fullPixels());
    QImage tile(img::kTile, img::kTile, QImage::Format_ARGB32_Premultiplied);
    for (int ty = visible.top() / img::kTile; ty <= visible.bottom() / img::kTile; ++ty)
        for (int tx = visible.left() / img::kTile; tx <= visible.right() / img::kTile; ++tx) {
            const auto* src = mask.tile(tx, ty);
            if (!src) continue;
            for (int y = 0; y < img::kTile; ++y) {
                auto* row = reinterpret_cast<QRgb*>(tile.scanLine(y));
                for (int x = 0; x < img::kTile; ++x) row[x] = tint[src->v[static_cast<size_t>(y) * img::kTile + x]];
            }
            p.drawImage(QRectF(fromDoc({double(tx * img::kTile), double(ty * img::kTile)}), QSizeF(tile.size()) * zoom_), tile);
        }
    p.restore();
}

void CanvasWidget::paintSelection(QPainter& p, const QRect& exposed)
{
    if (tools_->tool == Tool::SelectionBrush) {
        if (extras_.selectionEdges) paintSelectionTint(p, exposed);
        return;
    }
    const bool tracing = drag_ == Drag::Marquee || drag_ == Drag::Lasso || drag_ == Drag::Gradient ||
                         (polygon_ && polygonTool_ != Tool::FreeformPen);
    if (ants_.empty() && !tracing) return;
    if (!extras_.selectionEdges && !tracing) return; // Affichage › Afficher › Contours de la sélection, ou Extras
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    const AntsScale ants(p);
    const QBrush brush = ants.brush();
    p.setBrushOrigin(antsPhase_ * ants.line, 0);
    const QRect clip = ants.to.mapRect(QRectF(exposed)).toAlignedRect().adjusted(-ants.line, -ants.line, ants.line, ants.line);
    const auto at = [&](QPointF doc) { return ants.to.map(fromDoc(doc)); };
    // Un contour qui la remplacera cache la sélection : lassos polygonal et magnétique, Pièce et Déplacement basé sur le contenu
    // (PhotoCraft #11024)
    const Tool tool = tools_->tool;
    const bool replaced = dragOp_ == img::Mask::Op::Replace &&
                          ((polygon_ && (tool == Tool::PolygonLasso || tool == Tool::MagneticLasso)) ||
                           (drag_ == Drag::Lasso && (tool == Tool::Patch || tool == Tool::ContentAwareMove)));
    if (!replaced)
        for (const img::Edge& e : ants_) {
            const QRect r = ants.edge(e, zoom_, offset_);
            if (r.intersects(clip)) p.fillRect(r, brush);
        }
    if (drag_ == Drag::Patch && !patchOffset_.isNull()) {
        // Contour de la pièce glissée
        for (const img::Edge& e : ants_) p.fillRect(ants.edge(e, zoom_, offset_ + QPointF(patchOffset_) * zoom_), brush);
    }
    if (tracing) {
        p.setPen(QPen(brush, ants.line));
        p.setBrush(Qt::NoBrush);
        if (drag_ == Drag::Gradient) {
            p.drawLine(at(pressDoc_), at(gradientEnd()));
        } else if (drag_ == Drag::Marquee) {
            const QRect d = marqueeRect();
            const QRectF v = ants.to.mapRect(QRectF(fromDoc(d.topLeft()), QSizeF(d.width() * zoom_, d.height() * zoom_)));
            if (tools_->tool == Tool::EllipseMarquee ||
                (tools_->tool == Tool::OutlineFill && tools_->outlineFill.shape == OutlineFillSettings::Shape::Ellipse)) p.drawEllipse(v);
            else p.drawRect(v);
        } else {
            QPolygonF line;
            if (magnetic_) {
                for (const QPointF& pt : magneticOutline()) line << at(pt);
            } else {
                for (const QPointF& pt : path_) line << at(pt);
                for (const auto& [x, y] : draft_.points()) line << at({x, y});
                if (const auto end = draft_.band()) line << at({end->first, end->second});
            }
            if (tools_->tool == Tool::Lasso || tools_->tool == Tool::PolygonLasso || tools_->tool == Tool::MagneticLasso) {
                // Un trait plein tant que la sélection n'est pas faite, noir sur un bord clair ; les pointillés sont pour ce qui
                // est sélectionné. Pièce et Déplacement basé sur le contenu gardent les leurs (PhotoCraft #7495)
                for (QPointF& pt : line) pt = QPointF(std::round(pt.x()) + 0.5, std::round(pt.y()) + 0.5);
                p.setRenderHint(QPainter::Antialiasing, true);
                p.setPen(QPen(QColor(255, 255, 255, 140), 3 * ants.unit));
                p.drawPolyline(line);
                p.setPen(QPen(Qt::black, ants.unit));
                p.drawPolyline(line);
                p.setRenderHint(QPainter::Antialiasing, false);
            } else {
                p.drawPolyline(line);
            }
            if (magnetic_) {
                p.setPen(QPen(QColor(0, 0, 0, 180), ants.unit));
                p.setBrush(Qt::white);
                for (const size_t index : magnetic_->anchors())
                    p.drawRect(QRectF(line[static_cast<qsizetype>(index)] - QPointF(2, 2) * ants.unit, QSizeF(4, 4) * ants.unit));
            }
        }
    }
    p.restore();
}

void CanvasWidget::onSelectionChanged()
{
    if (!transformedAnts_.isEmpty()) update(transformedAnts_);
    transformedAnts_ = {};
    updateSelectionArea(); // efface l'ancien contour
    const img::Mask& m = session_->doc().selection();
    ants_ = img::outline(m);
    antsBounds_ = toQRect(m.bounds());
    if (ants_.empty() || (tools_->tool == Tool::SelectionBrush && !session_->transformingSelection())) antsTimer_.stop();
    else antsTimer_.start();
    updateSelectionArea();
}

void CanvasWidget::updateSelectionArea()
{
    if (antsBounds_.isEmpty()) return;
    const QRectF v(fromDoc(antsBounds_.topLeft()), QSizeF(antsBounds_.width() * zoom_, antsBounds_.height() * zoom_));
    update(v.toAlignedRect().adjusted(-2, -2, 2, 2));
}

// La vue sans les règles, qui la bordent en haut et à gauche : son milieu est celui de l'image, comme la vue de PhotoCraft. Les barres
// de défilement, elles, la couvrent
QRect CanvasWidget::viewRect() const
{
    const int lead = extras_.rulers ? 16 : 0;
    return rect().adjusted(lead, lead, 0, 0);
}

QRectF CanvasWidget::openArea() const
{
    const double t = hbar_ && screenMode_ == 0 ? style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, this) : 0, lead = extras_.rulers ? 16 : 0;
    return {lead, lead, std::max(0.0, width() - t - lead), std::max(0.0, height() - t - lead)};
}

// À une densité fractionnaire, la vue OpenGL déborde un peu du canevas, qui la coupe : son coin tombe sur un pixel entier de la
// fenêtre. Autant de l'autre côté : Qt pose alors chaque pixel de la surface sur un pixel de l'écran, sans en répéter ni en
// perdre une ligne ou une colonne
static void coverWithGl(const CanvasWidget& canvas, QWidget& gl)
{
    const double ratio = canvas.devicePixelRatioF();
    int step = 1;
    while (step <= 20 && std::abs(step * ratio - std::round(step * ratio)) > 1e-6) ++step;
    if (step > 20) step = 1;
    const QPoint corner = canvas.mapTo(canvas.window(), QPoint());
    const auto past = [step](int v) { return (v % step + step) % step; };
    const int x = past(corner.x()), y = past(corner.y());
    const QRect area = canvas.rect().adjusted(-x, -y, x, y);
    if (gl.geometry() != area) gl.setGeometry(area);
}

void CanvasWidget::updateScrollBars()
{
    if (!hbar_) return;
    if (gl_) coverWithGl(*this, *gl_);
    followSize(); // avant de borner le décalage à la taille du moment
    const int t = style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, this);
    hbar_->setGeometry(0, height() - t, width() - t, t);
    vbar_->setGeometry(width() - t, 0, t, height() - t);
    hbar_->raise();
    vbar_->raise();
    corner_->setGeometry(width() - t, height() - t, t, t);
    corner_->raise();
    const img::Document& doc = session_->doc();
    // Les barres et les marges se mesurent en pixels d’écran. L’étirement se
    // fait autour du centre de la vue, il déplace aussi le bord gauche.
    const bool aligned = scrollAxesAligned();
    const double stretch = aligned ? viewStretch() : 1.;
    const QSizeF image(doc.width() * zoom_ * stretch, doc.height() * zoom_);
    const QRectF open = openArea();
    const QSizeF view = open.size();
    QPointF shown = (aligned ? viewRotation().map(offset_) : offset_) - open.topLeft(); // depuis le coin libre
    // Dépassement coché, une image entière se déplace elle aussi ; sinon elle reste au centre (PhotoCraft, clamp_image)
    const bool overflows = aligned && (tools_->overscroll || image.width() > view.width() || image.height() > view.height());
    const auto kept = [](double imageSize) { return std::min(100.0, imageSize); };
    const double bars = viewRect().width() - view.width(); // la place des barres de défilement
    if (aligned && view.width() > 0 && view.height() > 0) {
        const auto constrain = [&](double offset, double imageSize, double viewSize) {
            if (!overflows) {
                // Garder le point sous le centre lors d’un changement de format, si toute l’image reste visible.
                if (stretch != 1. && offset >= 0 && offset + imageSize <= viewSize) return offset;
                return std::round((viewSize - imageSize) / 2);
            }
            // Une image entière au centre se pose sur un pixel entier, comme sans dépassement ; déplacée, elle reste où on l'a mise. Deux
            // centres : la zone libre, et la vue avec ses barres, celui de centerOn et du zoom
            if (stretch == 1. && imageSize <= viewSize)
                for (const double centre : {(viewSize - imageSize) / 2, (viewSize + bars - imageSize) / 2})
                    if (std::abs(offset - centre) <= 0.5) return std::round(centre);
            return std::clamp(offset, kept(imageSize) - imageSize, std::max(kept(imageSize) - imageSize, viewSize - kept(imageSize)));
        };
        const QPointF o(constrain(shown.x(), image.width(), view.width()), constrain(shown.y(), image.height(), view.height()));
        if (o != shown) {
            shown = o;
            offset_ = unrotate(shown + open.topLeft());
            update();
        }
    }
    syncingBars_ = true;
    const auto set = [&](QScrollBar* b, double imageSize, double viewSize, double left) {
        // L'étendue : l'image et ce qu'on peut dépasser, et la vue là où elle est
        const int value = static_cast<int>(std::lround(left));
        const double past = overflows ? std::max(0.0, viewSize - kept(imageSize)) : 0;
        const int max = std::max(value, static_cast<int>(std::lround(imageSize - viewSize + past)));
        b->setRange(std::min(static_cast<int>(std::lround(-past)), value), max);
        b->setPageStep(std::max(1, static_cast<int>(viewSize)));
        b->setSingleStep(std::max(1, static_cast<int>(viewSize / 20)));
        b->setValue(value);
        b->setEnabled(imageSize > viewSize + 0.5 || b->minimum() != b->maximum());
    };
    set(hbar_, image.width(), view.width(), -shown.x());
    set(vbar_, image.height(), view.height(), -shown.y());
    syncingBars_ = false;
}

// Le centre de la vue garde le même point du document quand elle change de taille, comme le centre de PhotoCraft (View.center) : la
// fenêtre, un panneau, une disposition. Qt ne dit pas l'ancienne taille d'un onglet caché. Des pixels entiers, pour rester net à
// 100 %, comptés depuis la taille : revenir à la même remet l'image à la même place
void CanvasWidget::followSize()
{
    const int lead = extras_.rulers ? 16 : 0;
    const QPoint now((width() + lead) / 2, (height() + lead) / 2);
    const auto before = std::exchange(centredAt_, now);
    if (before && !fitPending_) offset_ += now - *before;
}

// Un onglet caché garde la taille du moment où il a été quitté : il prend celle de l'onglet montré à sa place
void CanvasWidget::takeStackSize()
{
    if (isVisible() || fitPending_) return;
    const QWidget* stack = parentWidget();
    while (stack && !qobject_cast<const QStackedWidget*>(stack)) stack = stack->parentWidget();
    if (!stack) return;
    QWidget* page = static_cast<const QStackedWidget*>(stack)->currentWidget();
    const auto* shown = qobject_cast<const CanvasWidget*>(page);
    if (page && !shown) shown = page->findChild<CanvasWidget*>();
    if (!shown || shown == this || shown->size() == size()) return;
    resize(shown->size());
    followSize();
}

namespace {
// Le premier appui, cran de molette ou touche dans l'application finit les ajustements d'ouverture encore suivis
class FirstInput final : public QObject {
public:
    FirstInput(QObject* parent, std::function<void()> done) : QObject(parent), done_(std::move(done)) { qApp->installEventFilter(this); }

protected:
    bool eventFilter(QObject*, QEvent* e) override
    {
        switch (e->type()) {
        case QEvent::MouseButtonPress: case QEvent::MouseButtonDblClick: case QEvent::KeyPress: case QEvent::ShortcutOverride: case QEvent::Wheel:
        case QEvent::TabletPress: case QEvent::TouchBegin: case QEvent::NativeGesture:
            if (const auto done = std::exchange(done_, nullptr)) {
                done();
                deleteLater();
            }
            break;
        default: break;
        }
        return false;
    }

private:
    std::function<void()> done_;
};
} // namespace

void CanvasWidget::openFit()
{
    fitToWindow();
    // Un nouvel onglet s'ouvre au palier de zoom qui tient ; Taille écran remplit ensuite exactement (PhotoCraft #17927)
    if (openStop_) zoomToShown(std::max(nextZoomStop(shownZoom() * 1.002, false), minZoom()), viewRect().center());
    if (openActual_) zoomActual();
}

void CanvasWidget::resizeEvent(QResizeEvent*)
{
    const QWidget* main = window(); // la fenêtre principale, aussi depuis une fenêtre flottante
    while (main->parentWidget()) main = main->parentWidget()->window();
    // Au lancement, la fenêtre peut encore changer de taille après l'ajustement : il est refait, tant que la vue n'a pas bougé et que
    // rien n'a été touché. Une vue qui change seule de taille, sa fenêtre non, garde son zoom (PhotoCraft #24491)
    const bool again = openFit_ && main->size() != openFit_->window;
    if (openFit_ && (zoom_ != openFit_->zoom || QLineF(viewCentre(), openFit_->centre).length() * zoom_ > 1)) openFit_.reset();
    followSize();
    const bool first = fitPending_ && width() > 50 && height() > 50;
    if (first || (again && openFit_)) {
        openFit();
        fitPending_ = false;
    }
    if (gl_) coverWithGl(*this, *gl_); // elle se dessine aussitôt : le décalage de la nouvelle taille est déjà connu
    emit viewChanged();
    update(); // et de nouveau si la vue a été bornée ; sans cela l'image restait à son ancienne place
    if (first || openFit_) openFit_ = OpenFit{main->size(), zoom_, viewCentre()};
    if (first && !openFitWatch_) openFitWatch_ = new FirstInput(this, [this] { openFit_.reset(); });
}

QRect CanvasWidget::brushCursorRect(QPointF pos) const
{
    const img::BrushSettings b = tools_->strokeBrush();
    const bool block = tools_->tool == Tool::Eraser && tools_->eraserMode == EraserMode::Block;
    // Une pointe échantillonnée tournée peut atteindre les coins du carré du tampon.
    // L'anneau « Pointe pleine taille » d'une pointe douce déborde de la taille de la forme
    const double r = std::max(block ? 12.0 : std::max(1.0, b.size * zoom_ / 2) * (b.tip ? std::sqrt(2.0) : 1.0), ringKey_.extent);
    return QRectF(pos.x() - r, pos.y() - r, 2 * r, 2 * r).toAlignedRect().adjusted(-3, -3, 3, 3);
}

// De combien la vue tourne la pointe d'un trait. Seuls le Pinceau et la Gomme en mode Pinceau ont été mesurés, dans une vue qui
// n'est pas en miroir ; les autres gardent l'angle du document (PhotoCraft #28481)
double CanvasWidget::tipViewAngle() const
{
    if (drag_ == Drag::Paint) return heldTipAngle_;
    const bool measured = tools_->tool == Tool::Brush || (tools_->tool == Tool::Eraser && tools_->eraserMode == EraserMode::Brush);
    return measured && !viewFlipped_ && !tools_->ignoreSymmetry ? std::fmod(viewAngle_, 360.0) : 0;
}

// Contour de la pointe, centré sur l'origine, en points d'écran
QPainterPath CanvasWidget::brushCursorOutline(double& diameter, bool full, double halo, double& extent, bool& small)
{
    img::BrushSettings b = tools_->strokeBrush();
    b.viewAngle = static_cast<float>(tipViewAngle());
    const img::TipLean lean = tools_->painting() ? img::penTipLean(b, ringPose_) : img::TipLean{};
    const bool block = tools_->tool == Tool::Eraser && tools_->eraserMode == EraserMode::Block;
    // Une pointe ronde lissée suit la largeur mesurée ; le Crayon et la Gomme en mode Crayon ou Carré, leur taille
    const bool aliased = tools_->tool == Tool::Pencil || (tools_->tool == Tool::Eraser && tools_->eraserMode == EraserMode::Pencil);
    const bool ring = tools_->painting() && !block && !aliased && !b.square && !b.tip;
    const bool upright = b.roundness >= 1 && b.angle == 0;
    const double ringRadius = full ? img::brushFullRingRadius(b.size, b.hardness, upright) : img::brushRingRadius(b.size, b.hardness, upright);
    // Les outils qui posent la pointe comme Photoshop l'a mesurée la montrent là où elle peint
    const bool stamped = b.tip && !b.square && !aliased && !block && (tools_->tool == Tool::Brush || tools_->tool == Tool::Eraser || tools_->tool == Tool::HistoryBrush);
    const img::SampledTipPlace tipPlace = stamped ? img::sampledTipPlace(b, session_->doc().color.format.sample) : img::SampledTipPlace{b.size};
    // Pas de taille minimale au-delà du plus petit point : une pointe minuscule se montre à sa taille, entre quatre bras
    // (PhotoCraft #13602)
    diameter = block ? 16.0 : std::max(2 * paintcursors::kSmallTipDot, (ring ? 2 * ringRadius : tipPlace.size) * zoom_);
    double radius = diameter / 2;
    // La taille de la forme décide, pas seulement l'anneau : celui d'une pointe douce est bien en dedans d'elle
    // En Pointe normale, une pointe ronde, douce ou nette, passe aux quatre bras sous 5 points de taille (PhotoCraft #28576).
    // En Pointe pleine taille, une pointe douce y passe dès 3 points d'anneau, limite comprise (2 px à 100 %) ; une pointe nette
    // de 3 points garde son anneau (PhotoCraft #25432)
    const double reach = std::max(radius, b.size * zoom_ / 2);
    small = !block && (ring && upright && !full ? b.size * zoom_ < paintcursors::kSmallRoundTip - 1e-6
                       : ring && b.hardness < 1 ? reach <= paintcursors::kSmallTip / 2 + 1e-6
                                                : reach < paintcursors::kSmallTip / 2);
    extent = radius;
    // Dans une vue tournée, la pointe garde son angle à l'écran ; pendant un trait, celui de l'appui (PhotoCraft #28481)
    const double turn = tools_->painting() && img::tipFollowsScreen(b) ? tipViewAngle() : 0;
    b.angle += lean.angle; // après upright : tourner une pointe ronde n'y change rien
    QTransform place;
    QPainterPath outline;
    if (tools_->painting() && !block && !b.square && b.tip) {
        // La géométrie locale ne change ni avec le zoom, ni avec l'angle ou la taille.
        if (outlineTip_.lock() != b.tip || outlineFull_ != full) {
            outlineTip_ = b.tip;
            outlineFull_ = full;
            tipOutline_.clear();
            for (const auto& ring : img::sampledTipOutline(*b.tip, full)) {
                tipOutline_.moveTo(ring.front().first, ring.front().second);
                for (size_t i = 1; i < ring.size(); ++i) tipOutline_.lineTo(ring[i].first, ring[i].second);
                tipOutline_.closeSubpath();
            }
        }
        if (!tipOutline_.isEmpty()) {
            place.rotate(-b.angle - turn);
            place.scale(b.flipX ? -radius : radius, (b.flipY ? -radius : radius) * std::clamp(std::max(b.roundness, 1 / b.size), 0.01f, 1.f)); // un pixel d'épaisseur au moins
            place.translate(tipPlace.dx, tipPlace.dy);
            outline = place.map(tipOutline_);
            extent = 0;
            for (int i = 0; i < outline.elementCount(); ++i) extent = std::max(extent, std::hypot(outline.elementAt(i).x, outline.elementAt(i).y));
            small = !block && std::max(extent, radius) < paintcursors::kSmallTip / 2;
        }
    }
    if (outline.isEmpty() && (block || (aliased && !b.square && !b.tip && std::lround(b.size) < 4))) {
        // Le Carré de la Gomme, et le Crayon jusqu'à 3 pixels : son tampon remplit alors tout son carré (PhotoCraft #2662)
        outline.addRect(QRectF(-radius, -radius, diameter, diameter));
        extent = radius * std::sqrt(2.0);
    }
    if (outline.isEmpty()) {
        const bool ellipse = tools_->painting() && !block && !b.square && b.roundness < 0.999f;
        if (ellipse) place.rotate((b.flipX != b.flipY ? b.angle : -b.angle) - turn);
        // Un cercle plus fin garde le bord extérieur du trait le plus gras : il paraît aussi grand à toute épaisseur
        if (!ellipse && !small) radius += (3 - halo) / 2;
        outline.addEllipse(QPointF(), radius, ellipse ? std::max(0.5, radius * b.roundness) : radius);
        outline = place.map(outline);
        extent = radius;
    }
    // Un stylet penché allonge ou raccourcit la pointe du côté où il penche (PhotoCraft #28480)
    if (lean.projection.active() && !block) {
        const double ax = std::cos(lean.projection.angle), ay = -std::sin(lean.projection.angle), k = lean.projection.scale - 1;
        outline = QTransform(1 + k * ax * ax, k * ax * ay, k * ax * ay, 1 + k * ay * ay, 0, 0).map(outline);
        extent *= std::max(1.0, 1 + k);
        small = false;
    }
    return outline;
}

// La couleur de départ reste fixe pendant le trait, même quand on repeint sous le pointeur.
void CanvasWidget::updateBrushTone(QPointF pos)
{
    if (drag_ != Drag::None) return;
    const Checkerboard& checker = Checkerboard::current;
    const auto gray = [](QColor c) { return 0.299 * c.red() + 0.587 * c.green() + 0.114 * c.blue(); };
    const double clear = checker.cell ? (gray(checker.light) + gray(checker.dark)) / 2 : 255;
    const QPointF at = toDoc(pos);
    darkBrushCursor_ = img::darkBrushCursor(pyramid_, qFloor(at.x()), qFloor(at.y()), zoom_, clear);
}

// Signe au centre de l'anneau : 0 aucun, 1 « − », 2 « + ». Sélection rapide : avec une sélection, Maj ajoute et Alt (ou
// Maj + Alt) soustrait ; sinon, le mode de la barre d'options. Pendant un trait, les touches de l'appui (PhotoCraft #28278).
// Ctrl n'a pas été mesuré : le mode seul
int CanvasWidget::brushCursorMark() const
{
    if (tools_->tool == Tool::QuickSelection) {
        Qt::KeyboardModifiers mods = mods_;
        if (drag_ == Drag::Quick && !path_.empty()) {
            mods = pressMods_;
            if (quickMovesOutline(path_.front(), mods)) mods |= Qt::ShiftModifier; // sorti de la sélection : le trait ajoutera
        }
        if ((mods & (Qt::ShiftModifier | Qt::AltModifier)) && !(mods & Qt::ControlModifier) && session_->doc().hasSelection())
            return mods & Qt::AltModifier ? 1 : 2;
        return tools_->quick.op == img::Mask::Op::Subtract ? 1 : tools_->quick.op == img::Mask::Op::Add ? 2 : 0;
    }
    if (tools_->tool != Tool::SelectionBrush) return 0;
    // Le Pinceau de sélection garde toujours un signe au centre de l'anneau (PhotoCraft #20339).
    return selectionBrushSubtracts(*tools_, session_->doc(), mods_) ? 1 : 2;
}

// Un appui de Sélection rapide à cet endroit déplace le contour au lieu de peindre : mode Nouvelle sélection, dans la
// sélection, sans Maj ni Alt (PhotoCraft #12925)
bool CanvasWidget::quickMovesOutline(QPointF docPos, Qt::KeyboardModifiers mods) const
{
    if (tools_->tool != Tool::QuickSelection || tools_->quick.op != img::Mask::Op::Replace || (mods & (Qt::ShiftModifier | Qt::AltModifier))) return false;
    if (!session_->doc().hasSelection() || !formatRefusal(tools_->tool, session_->doc().color.format).isEmpty()) return false;
    return session_->doc().selection().at(static_cast<int>(std::floor(docPos.x())), static_cast<int>(std::floor(docPos.y()))) > 0;
}

// Le pointeur montre alors le curseur de déplacement du contour ; pendant le geste, tant qu'il reste dans la sélection
bool CanvasWidget::quickShowsMove() const
{
    if (drag_ == Drag::Quick && !path_.empty())
        return quickMovesOutline(path_.front(), pressMods_) && quickMovesOutline(toDoc(lastPos_), pressMods_);
    return drag_ == Drag::None && hover_ && quickMovesOutline(toDoc(lastPos_), mods_);
}

void CanvasWidget::syncQuickCursor()
{
    if (tools_->tool != Tool::QuickSelection || spaceDown_) return;
    if (quickShowsMove() == quickMove_) {
        if (brushPointer_ && !quickMove_) syncBrushPointer(lastPos_); // le signe, à la nouvelle position
        return;
    }
    updateCursorShape();
    update();
}

// Croix au centre de la pointe (PhotoCraft, cursor_policy.rs) : la préférence, sauf le Tampon de duplication et le
// Correcteur, qui la montrent aussi avec Alt (le point source), la Gomme d'arrière-plan, le Remplacement de couleur et
// l'outil Supprimer, qui la montrent toujours, et les outils de sélection, qui ont leurs propres signes
bool CanvasWidget::brushTipCentre() const
{
    const Tool tool = tools_->tool;
    const bool alt = QGuiApplication::queryKeyboardModifiers() & Qt::AltModifier;
    const bool show = extras_.prefs.showCrosshairInBrushTip;
    if (tool == Tool::SelectionBrush || (tool == Tool::QuickSelection && brushCursorMark())) return false;
    if (tool == Tool::CloneStamp || tool == Tool::Healing) return alt || show;
    return show || tool == Tool::BackgroundEraser || tool == Tool::ColorReplacement || tool == Tool::Remove;
}

// Alt avec « Pointe normale » : la cible de prélèvement, à toute taille de pointe, pour le Correcteur (PhotoCraft #12113),
// le Tampon de duplication (#12610) et le Correcteur localisé (#12561) ; ces deux derniers gardent leur pointe avec
// Ctrl + Alt, le geste de redimensionnement. Verr. maj garde la croix précise ; les autres réglages n'ont pas été mesurés
bool CanvasWidget::sampleTargetCursor() const
{
    const Tool tool = tools_->tool;
    const Qt::KeyboardModifiers held = QGuiApplication::queryKeyboardModifiers();
    const bool sampler = tool == Tool::Healing || ((tool == Tool::CloneStamp || tool == Tool::SpotHealing) && !(held & Qt::ControlModifier));
    return sampler && (held & Qt::AltModifier) && drag_ == Drag::None && extras_.prefs.paintingCursor == static_cast<int>(img::PaintingCursor::NormalTip) &&
           !CapsLock::instance().on();
}

img::BrushPointer CanvasWidget::brushPointerKind() const
{
    const Preferences& prefs = extras_.prefs;
    const bool eraser = tools_->tool == Tool::Eraser;
    img::BrushPointerState s;
    s.cursor = static_cast<img::PaintingCursor>(std::clamp(prefs.paintingCursor, 0, 3));
    s.onlyCrosshairWhilePainting = prefs.showOnlyCrosshairWhilePainting;
    s.noCursorWhilePainting = prefs.noCursorWhilePainting;
    s.capsLock = CapsLock::instance().on();
    s.stroking = drag_ == Drag::Paint || drag_ == Drag::SelectBrush || drag_ == Drag::Quick;
    s.block = eraser && tools_->eraserMode == EraserMode::Block;
    s.aliased = tools_->tool == Tool::Pencil || (eraser && tools_->eraserMode == EraserMode::Pencil);
    s.centre = brushTipCentre();
    return img::brushPointer(s);
}

void CanvasWidget::paintBrushRing(QPainter& p, const RingKey& ring, QPointF at) const
{
    paintcursors::paintRing(p, ring.outline.translated(at), ring.halo, ring.dark);
    if (ring.small) paintcursors::paintSmallTipArms(p, at, ring.extent, ring.dark); // les bras font la croix (PhotoCraft #13602)
    else if (ring.centre) paintcursors::paintCentre(p, at, ring.dark);
    if (ring.mark) {
        const bool plus = ring.mark == 2;
        const double half = std::clamp(ring.diameter / 4, 1.0, 4.0);
        const QLineF lines[] = {{at - QPointF(half, 0), at + QPointF(half, 0)},
                                {at - QPointF(0, half), at + QPointF(0, half)}};
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor(0, 0, 0, 180), 3));
        p.drawLines(lines, plus ? 2 : 1);
        p.setPen(QPen(Qt::white, 1));
        p.drawLines(lines, plus ? 2 : 1);
        p.restore();
    }
}

// Le pointeur est le curseur du système tant que sa taille le permet : il suit alors la souris sans attendre l'image
// suivante. Au-delà, l'anneau est peint dans la vue et le curseur du système disparaît. Jamais les deux ensemble.
QPainterPath CanvasWidget::pencilFootprint(QPointF pos)
{
    const bool eraser = tools_->tool == Tool::Eraser;
    if (tools_->tool != Tool::Pencil && !(eraser && tools_->eraserMode == EraserMode::Pencil)) return {};
    // Sous un pixel d'écran par pixel du document, les marches ne se voient pas
    if (zoom_ * std::min(1.0, viewStretch()) * devicePixelRatioF() < 0.99) return {};
    img::BrushSettings b = eraser ? tools_->eraser : tools_->strokeBrush();
    // Penché, l'anneau lisse montre l'allongement, que ces pixels n'ont pas
    const img::TipLean lean = img::penTipLean(b, ringPose_);
    if (lean.projection.active()) return {};
    b.angle += lean.angle;
    const img::PixelFormat format = session_->doc().color.format;
    const img::Layer* layer = session_->doc().activeLayer();
    const auto color = session_->grayTarget() ? img::coverageColor(format.sample) : layer ? layer->pixels.color() : nullptr;
    const PencilShape* held = pencilShape_ ? &*pencilShape_ : nullptr;
    if (!held || held->tip.lock() != b.tip || held->sampled != bool(b.tip) || held->size != b.size || held->hardness != b.hardness || held->angle != b.angle ||
        held->roundness != b.roundness || held->flipX != b.flipX || held->flipY != b.flipY || held->color != color) {
        PencilShape made{b.tip, b.size, b.hardness, b.angle, b.roundness, b.flipX, b.flipY, bool(b.tip), color, {}};
        for (const auto& ring : img::pencilOutline(b, color)) {
            made.outline.moveTo(ring.front()[0], ring.front()[1]);
            for (size_t i = 1; i < ring.size(); ++i) made.outline.lineTo(ring[i][0], ring[i][1]);
            made.outline.closeSubpath();
        }
        pencilShape_ = std::move(made);
    }
    const QPointF at = toDoc(pos);
    const auto step = [&](double v) { return double(img::pencilCenter(img::pencilPointer(v, b.size), b.size)) - double(img::pencilCenter(0, b.size)); };
    return pencilShape_->outline.translated(step(at.x()), step(at.y()));
}

QRect CanvasWidget::footprintRect() const
{
    if (footprint_.isEmpty()) return {};
    const QRectF box = footprint_.boundingRect();
    return QRectF(fromDoc(box.topLeft()), fromDoc(box.bottomRight())).normalized().toAlignedRect().adjusted(-4, -4, 4, 4);
}

void CanvasWidget::setFootprint(QPainterPath path)
{
    if (path == footprint_) return;
    if (!footprint_.isEmpty()) update(footprintRect());
    footprint_ = std::move(path);
    if (!footprint_.isEmpty()) update(footprintRect());
}

void CanvasWidget::paintFootprint(QPainter& p) const
{
    // Une vue droite garde chaque côté sur des pixels d'écran entiers
    const double ratio = devicePixelRatioF();
    QPainterPath shown = footprint_;
    for (int i = 0; i < shown.elementCount(); ++i) {
        QPointF at = fromDoc({shown.elementAt(i).x, shown.elementAt(i).y});
        if (!viewTransformed()) at = {(std::floor(at.x() * ratio) + 0.5) / ratio, (std::floor(at.y() * ratio) + 0.5) / ratio};
        shown.setElementPositionAt(i, at.x(), at.y());
    }
    paintcursors::paintRing(p, shown, ringKey_.halo, ringKey_.dark);
}

// Au-delà de 2 000 pixels d'écran, Photoshop montre la croix précise : la Pointe normale compte la taille de la forme, la
// Pointe pleine taille le plus grand côté de son contour (PhotoCraft #25361, #25589)
bool CanvasWidget::brushRingTooWide(bool full)
{
    constexpr double limit = 2000.01;
    const img::BrushSettings b = tools_->strokeBrush();
    const double ratio = devicePixelRatioF(), nominal = b.size * zoom_ * ratio;
    if (!tools_->painting() || (tools_->tool == Tool::Eraser && tools_->eraserMode == EraserMode::Block)) return false;
    if (!full) return nominal > limit;
    if (nominal * 4 <= limit) return false; // une pointe douce déborde de moins du double
    double diameter = 0, extent = 0;
    bool small = false;
    const QTransform view = viewRotation();
    const QRectF box = QTransform(view.m11(), view.m12(), view.m21(), view.m22(), 0, 0).map(brushCursorOutline(diameter, true, 0, extent, small)).boundingRect();
    return std::max(box.width(), box.height()) * ratio > limit;
}

void CanvasWidget::syncBrushPointer(QPointF pos)
{
    // « Choisir un objet » s'allume et s'éteint dans la barre d'options, ou seul après un objet : la pointe suit
    if (tools_->tool == Tool::AdjustmentBrush && drag_ == Drag::None && brushPointer_ == tools_->adjustmentBrush.chooseObject) {
        updateCursorShape();
        return;
    }
    if (!brushPointer_) return setFootprint({});
    if (drag_ == Drag::BrushResize) {
        // L'aperçu de la taille est peint à l'endroit de l'appui ; le Pinceau montre à côté la flèche du système, les autres
        // outils la cachent (PhotoCraft #25363)
        const Qt::CursorShape shape = tools_->tool == Tool::Brush ? Qt::ArrowCursor : Qt::BlankCursor;
        if (cursor().shape() != shape) setCursor(shape);
        setFootprint({});
        ringKey_ = {};
        return;
    }
    RingKey key;
    key.ratio = devicePixelRatioF();
    img::BrushPointer kind = brushPointerKind();
    const bool full = kind == img::BrushPointer::FullRing;
    if ((full || kind == img::BrushPointer::NormalRing) && brushRingTooWide(full)) kind = img::BrushPointer::Precise;
    const bool target = sampleTargetCursor();
    key.kind = target ? kSampleTarget : static_cast<int>(kind);
    if (target || (kind != img::BrushPointer::NormalRing && kind != img::BrushPointer::FullRing)) {
        // Icône, croix ou rien : toujours un curseur du système, sans rapport avec la taille de la pointe
        key.tool = static_cast<int>(tools_->tool);
        setFootprint({});
        if (ringKey_ == key) return;
        if (std::exchange(ringPainted_, false)) update(); // l'anneau peint dans la vue s'en va
        if (target) setCursor(paintcursors::sampleTarget(key.ratio));
        else if (kind == img::BrushPointer::Hidden) setCursor(Qt::BlankCursor);
        else if (kind == img::BrushPointer::Icon) setCursor(paintcursors::toolIcon(QLatin1String(toolInfo(tools_->tool).icon), key.ratio));
        else if (kind == img::BrushPointer::Precise) setCursor(paintcursors::precise(key.ratio));
        else setCursor(paintcursors::cross(key.ratio));
        ringKey_ = std::move(key);
        return;
    }
    updateBrushTone(pos);
    key.halo = img::brushOutlineWidth(extras_.prefs.brushTipOutline);
    const bool pencil = tools_->tool == Tool::Pencil || (tools_->tool == Tool::Eraser && tools_->eraserMode == EraserMode::Pencil);
    QPainterPath pixels = pencilFootprint(pos);
    // Le pointeur du Crayon n'est que sa croix : ses pixels, dans la vue, avancent d'un pixel entier à la fois
    if (pixels.isEmpty()) key.outline = brushCursorOutline(key.diameter, kind == img::BrushPointer::FullRing, key.halo, key.extent, key.small);
    const QTransform view = viewRotation();
    key.view = QTransform(view.m11(), view.m12(), view.m21(), view.m22(), 0, 0);
    key.dark = darkBrushCursor_;
    key.mark = brushCursorMark();
    key.centre = pencil || brushTipCentre();
    const bool same = ringKey_ == key;
    if (!same) ringKey_.halo = key.halo, ringKey_.dark = key.dark;
    setFootprint(std::move(pixels));
    if (same) return;
    const QRectF box = key.view.map(key.outline).boundingRect();
    const double marks = key.small ? key.extent + paintcursors::kSmallTipGap + paintcursors::kSmallTipArm : 5.0;
    const int half = static_cast<int>(std::ceil(std::max({-box.left(), box.right(), -box.top(), box.bottom(), marks}))) + 3;
    const bool painted = (2 * half + 1) * key.ratio > kMaxRingCursor;
    if (ringPainted_ != painted) update();
    ringPainted_ = painted;
    if (ringPainted_) {
        if (cursor().shape() != Qt::BlankCursor) setCursor(Qt::BlankCursor);
    } else {
        QPixmap image(QSize(2 * half + 1, 2 * half + 1) * key.ratio);
        image.setDevicePixelRatio(key.ratio);
        image.fill(Qt::transparent);
        QPainter p(&image);
        p.setTransform(key.view * QTransform::fromTranslate(half + 0.5, half + 0.5)); // le centre du pixel actif
        paintBrushRing(p, key, {});
        p.end();
        setCursor(QCursor(image, half, half));
    }
    ringKey_ = std::move(key);
}

QPixmap CanvasWidget::brushPointer(QPoint* topLeft) const
{
    if (!brushPointer_ || ringPainted_ || !hover_ || cursor().shape() != Qt::BitmapCursor) return {};
    if (topLeft) *topLeft = viewRotation().map(lastPos_).toPoint() - cursor().hotSpot();
    return cursor().pixmap();
}

// Un trait en cours prend les touches des commandes et n'en fait rien : Suppr, Annuler ou une lettre d'outil changeraient ce
// qui est sous lui. Restent Échap, la barre d'espace, les touches de modification et les pas de taille et de dureté de la
// forme (PhotoCraft #31184). Un contour de Lasso en cours les prend de même (#34063)
static bool heldByStroke(const QKeyEvent& e)
{
    switch (e.key()) {
    case Qt::Key_Escape: case Qt::Key_Space: case Qt::Key_Shift: case Qt::Key_Control: case Qt::Key_Alt: case Qt::Key_AltGr: case Qt::Key_Meta:
    case Qt::Key_BracketLeft: case Qt::Key_BracketRight: case Qt::Key_BraceLeft: case Qt::Key_BraceRight: return false;
    default: return true;
    }
}

bool CanvasWidget::strokeContinues() const { return lineStart().has_value(); }

// Fin du trait d'où part la ligne du Maj + clic. Le Crayon, la Gomme, le Tampon de duplication, Densité − et le Correcteur (#33993) l'oublient après un pas en
// arrière dans l'historique, même refait ou suivi d'autres étapes ; les autres outils la gardent (PhotoCraft #28495, #33044,
// #33103, #33271, #33522)
std::optional<CanvasWidget::StrokePoint> CanvasWidget::lineStart() const
{
    if (!strokeEnd_ || strokeBreaks_ != tools_->lineBreaks) return std::nullopt;
    // Sur un calque ajouté depuis le dernier trait, le Pinceau pose un seul tampon (PhotoCraft #32202) ; l'arrière-plan devenu
    // calque, et l'inverse, gardent leur âge
    if (const img::Layer* active = session_->doc().activeLayer(); active && tools_->tool == Tool::Brush && active->firstUid() > strokeLayers_) return std::nullopt;
    const img::History& h = session_->history();
    if (strokeStepsBack_ == h.stepsBack()) return strokeEnd_;
    if (tools_->tool == Tool::Pencil || tools_->tool == Tool::Eraser || tools_->tool == Tool::CloneStamp || tools_->tool == Tool::Dodge ||
        tools_->tool == Tool::Healing) return std::nullopt;
    if (tools_->tool != Tool::Brush && tools_->tool != Tool::HistoryBrush) return strokeEnd_;
    // Le Pinceau et la Forme d'historique (#33985) repartent du dernier trait encore en vigueur, chacun le sien ; sans trait, le clic pose un seul tampon
    for (int i = h.index(); i >= 0; --i)
        for (const BrushEnd& end : brushEnds_)
            if (end.state == h.stateId(i) && end.tool == tools_->tool) return end.at;
    return std::nullopt;
}

// Un trait du Pinceau ou de la Forme d'historique vient de former l'état courant
void CanvasWidget::noteBrushEnd()
{
    const img::History& h = session_->history();
    if (!strokeEnd_ || h.index() < 0) return;
    std::erase_if(brushEnds_, [&](const auto& end) {
        for (int i = 0; i < h.count(); ++i)
            if (h.stateId(i) == end.state) return end.state == h.stateId(h.index()) && end.tool == tools_->tool;
        return true;
    });
    brushEnds_.push_back({h.stateId(h.index()), tools_->tool, *strokeEnd_});
}

std::optional<QLineF> CanvasWidget::linePreview() const
{
    if (!shiftHeld_ || altHeld_ || !strokeContinues() || drag_ != Drag::None || !hover_ || !tools_->painting() || tools_->tool == Tool::ArtHistoryBrush) return std::nullopt;
    const QLineF line(fromDoc(lineStart()->at), lastPos_);
    if (line.length() < 2) return std::nullopt; // PhotoCraft (StraightLinePreview) : rien sous 2 points d'écran
    return line;
}

void CanvasWidget::holdAlt(bool held)
{
    if (std::exchange(altHeld_, held) != held && shiftHeld_ && strokeEnd_ && tools_->painting()) update();
}

void CanvasWidget::holdShift(bool held)
{
    if (shiftHeld_ == held) return;
    shiftHeld_ = held;
    if (strokeEnd_ && tools_->painting()) update();
}

std::pair<bool, bool> CanvasWidget::pixelLocks() const
{
    const img::Document& d = session_->doc();
    bool all = false, pixels = false;
    for (int i = d.activeOrNone(); i >= 0; i = d.parentOf(i)) {
        const img::Layer& l = d.layer(i);
        all = all || (l.locks & img::LockAll);
        pixels = pixels || ((l.locks & img::LockPixels) && !l.artboard);
    }
    return {all, pixels};
}

// « Créer un nouveau calque lors du tracé au pinceau » : le verrou du calque, qui reste tel quel, ne compte pas ; celui d'un
// groupe autour, si, le nouveau calque y serait aussi (PhotoCraft #31702)
bool CanvasWidget::brushesNewLayer() const
{
    const img::Layer* l = session_->doc().activeLayer();
    return tools_->tool == Tool::Brush && tools_->createNewLayerWhenBrushing && l && (l->text || l->smart) && !session_->grayTarget() &&
           !session_->editingFilterMask() && !(l->groupLocks & (img::LockAll | img::LockPixels));
}

// Un verrou empêche-t-il l'outil de peindre les pixels du calque actif ? Dans tous les modes : Tout verrouiller sur le calque ou
// un groupe autour de lui, même masqué, pour tous les outils de peinture ; Verrouiller les pixels sur le calque visible, pour
// les seuls outils relevés. La transparence et la position n'arrêtent aucun outil (PhotoCraft #28277)
bool CanvasWidget::lockBlocks(Tool tool) const
{
    bool pixelsBlock = false;
    switch (tool) {
    case Tool::Brush: case Tool::Pencil: case Tool::PaintBucket: case Tool::Dodge: case Tool::CloneStamp: pixelsBlock = true; break;
    case Tool::Eraser: case Tool::Gradient: case Tool::PatternStamp: case Tool::Healing: case Tool::SpotHealing: case Tool::Remove:
    case Tool::MixerBrush: case Tool::HistoryBrush: case Tool::ArtHistoryBrush: case Tool::BackgroundEraser: case Tool::MagicEraser:
    case Tool::Blur: case Tool::Sharpen: case Tool::Smudge: case Tool::Burn: case Tool::Sponge: break;
    default: return false;
    }
    const img::Document& d = session_->doc();
    const img::Layer* l = d.activeLayer();
    if (!l || !l->hasPixels() || l->smart || l->text || l->shape || l->fill || session_->grayTarget() || session_->editingFilterMask()) return false;
    const auto [all, pixels] = pixelLocks();
    return all || (pixelsBlock && pixels && d.shown(d.active()));
}

// Le glisser du Dégradé serait-il refusé par un verrou, sur un calque de pixels ou un groupe ? En mode Dégradé, la règle de
// la pose du calque : Tout verrouiller sur un des calques choisis, hors plan de travail. En mode classique, celle des outils
// de peinture, et le groupe verrouillé (PhotoCraft #28277)
bool CanvasWidget::gradientLocked() const
{
    const img::Document& d = session_->doc();
    const img::Layer* l = d.activeLayer();
    if (!l) return false;
    if (!liveGradientMode())
        return lockBlocks(Tool::Gradient) || (l->group && !session_->grayTarget() && !session_->editingFilterMask() && pixelLocks().first);
    const bool raster = l->hasPixels() && !l->smart && !l->text && !l->shape && !l->fill;
    if (!raster && !l->group) return false;
    bool locked = false;
    for (const int i : d.selectedLayers()) {
        int top = i;
        while (d.parentOf(top) >= 0) top = d.parentOf(top);
        if (d.layer(top).artboard) return false;
        locked = locked || (d.layer(i).allLocks() & img::LockAll);
    }
    return locked;
}

// Le curseur et le refus au clic ont des règles distinctes dans PhotoCraft.
// Par exemple, deux composantes ne suffisent pas à remplacer une couleur, mais gardent la pointe.
bool CanvasWidget::paintCursorBlocked() const
{
    const auto tool = tools_->tool;
    const auto mode = session_->doc().color.format.mode;
    // Les pixels d'un groupe ou d'un plan de travail ne se peignent pas ; son masque, si (PhotoCraft #13090)
    if ((tools_->painting() && tool != Tool::AdjustmentBrush) || tool == Tool::PaintBucket || tool == Tool::MagicEraser || tool == Tool::RedEye) {
        const img::Layer* active = session_->doc().activeLayer();
        if (active && active->group && !session_->grayTarget() && !session_->editingFilterMask()) return true;
    }
    if (tool == Tool::Gradient) return gradientLocked();
    if (lockBlocks(tool)) return true;
    {
        // Le contenu d'un objet dynamique ou d'un calque de remplissage ne se peint pas : un seul calque choisi et visible, dans
        // tous les modes (PhotoCraft #19625, #28282). Le Pinceau et le Pot de peinture non plus sur un calque de texte (#16815)
        const auto& d = session_->doc();
        const img::Layer* active = d.activeLayer();
        const bool pixels = active && !session_->grayTarget() && !session_->editingFilterMask() && d.shown(d.active());
        // Les autres outils de peinture non plus (#28274) ; ceux qui n'y sont pas n'ont pas été relevés
        if (pixels && active->text && !brushesNewLayer())
            switch (tool) {
            case Tool::Brush: case Tool::PaintBucket: case Tool::Pencil: case Tool::Eraser: case Tool::CloneStamp: case Tool::PatternStamp:
            case Tool::Healing: case Tool::SpotHealing: case Tool::Remove: case Tool::MixerBrush: case Tool::HistoryBrush: case Tool::BackgroundEraser:
            case Tool::MagicEraser: case Tool::ColorReplacement: case Tool::Blur: case Tool::Smudge: case Tool::Dodge: return true;
            default: break;
            }
        // Le Pinceau garde sa pointe là où il peint un nouveau calque au-dessus d'un objet dynamique
        if (pixels && (active->smart || (active->fill && !active->shape)) && d.selectedLayers().size() == 1 && !brushesNewLayer())
            switch (tool) {
            case Tool::Brush: case Tool::Pencil: case Tool::Eraser: case Tool::PaintBucket: case Tool::CloneStamp: case Tool::HistoryBrush:
            case Tool::Blur: case Tool::Dodge: case Tool::Smudge: case Tool::SpotHealing: case Tool::MixerBrush: case Tool::BackgroundEraser:
            case Tool::PatternStamp: case Tool::ArtHistoryBrush: case Tool::Sharpen: case Tool::Burn: case Tool::Sponge: case Tool::Healing:
            case Tool::MagicEraser: case Tool::ColorReplacement: return true;
            default: break;
            }
        // Le verrou du calque lui-même, quelle que soit la cible (#11957)
        if (tool == Tool::MixerBrush) return active && (active->locks & img::LockAll);
    }
    // Densité et Goutte d'eau refusent Couleurs indexées et Bitmap : le pointeur le dit avant l'appui (PhotoCraft #12817) ;
    // non mesuré pour la Netteté et le Doigt
    if ((tool == Tool::Dodge || tool == Tool::Burn || tool == Tool::Sponge || tool == Tool::Blur || tool == Tool::ArtHistoryBrush) &&
        (mode == img::ColorMode::Indexed || mode == img::ColorMode::Bitmap)) return true;
    // Retirer refuse les pixels d'une image en couleurs indexées ; ses autres cibles et modes n'ont pas été mesurés (#32973)
    if (tool == Tool::Remove && mode == img::ColorMode::Indexed && !session_->grayTarget()) return true;
    if (tool != Tool::HistoryBrush && tool != Tool::BackgroundEraser && tool != Tool::MagicEraser && tool != Tool::ColorReplacement) return false;
    const auto& doc = session_->doc();
    const auto format = doc.color.format;
    const bool rgb = format.mode == img::ColorMode::Rgb;
    const bool rgb8 = rgb && format.sample == img::SampleType::U8;
    const auto* l = doc.activeLayer();
    const bool alpha = session_->alphaTarget() >= 0;
    const bool mask = session_->editingMask() && !session_->editingFilterMask();
    const bool raster = l && l->hasPixels() && !l->smart && !l->text && !l->shape;
    // #18097, #19627 et #20162 : ne pas étendre aux autres profondeurs les mesures faites en RVB 8 bits.
    if (tool == Tool::BackgroundEraser) {
        if (mask) return rgb8 || (l && !l->adjustment);
        if (alpha) return rgb8;
        return !session_->grayTarget() && session_->allColorsTargeted() && format.sample == img::SampleType::F32;
    }
    if (tool == Tool::MagicEraser)
        return rgb8 && (alpha || (mask && l && (raster || l->adjustment || l->fill)));
    if (tool == Tool::ColorReplacement) {
        if (alpha) return rgb;
        if (!l || session_->editingFilterMask()) return false;
        const bool shown = doc.shown(doc.active());
        const auto [all, pixels] = pixelLocks();
        if (!mask && (raster || l->group) && (all || (shown && pixels))) return true;
        if (!rgb || !shown || l->pixelsLocked()) return false;
        if (mask) return l->mask && l->mask->shown() && (raster || l->adjustment || (rgb8 && l->fill));
        return std::has_single_bit(session_->colorTarget()) || (l->smart && session_->allColorsTargeted());
    }
    // #19628 : les autres refus de source conservent l'alerte au clic et la pointe habituelle.
    if (!rgb8 || !session_->grayTarget()) return false;
    const auto& h = session_->history();
    if (!h.hasSource() || h.sourceFormat() != format ||
        h.sourceWidth() != doc.width() || h.sourceHeight() != doc.height()) return false;
    if (alpha ? session_->spotTarget() : !mask || !l || !(raster || l->adjustment || l->fill)) return false;
    return !session_->historyPaintSource(false);
}

bool CanvasWidget::showsBrush() const
{
    if (paintCursorBlocked() || quickShowsMove()) return false;
    return tools_->painting() || tools_->tool == Tool::QuickSelection || tools_->tool == Tool::SelectionBrush;
}

void CanvasWidget::updateBrushOutline(QPointF pos)
{
    if (!showsBrush()) return;
    syncBrushPointer(pos);
    // Incrustation de la source sur toute la vue : elle suit le pointeur
    if ((tools_->tool == Tool::CloneStamp || tools_->tool == Tool::Healing) && (tools_->clone.overlay.show || cloneOverlayHeld()) && tools_->clone.slot().source) {
        update();
        return;
    }
    if (shiftHeld_ && strokeEnd_) { // la ligne du Maj + clic traverse la vue
        update();
        return;
    }
    if (!ringPainted_) return; // le système déplace l'anneau
    update(brushCursorRect(lastPos_));
    update(brushCursorRect(pos));
}

// Outils où Alt donne la Pipette pour cet appui (PhotoCraft #417, #11906, Gomme magique #11998)
static bool altPicks(Tool t, Qt::KeyboardModifiers mods)
{
    if (!(mods & Qt::AltModifier) || (mods & Qt::ControlModifier)) return false;
    return t == Tool::Brush || t == Tool::Pencil || t == Tool::ColorReplacement || t == Tool::Gradient || t == Tool::PaintBucket ||
           t == Tool::BackgroundEraser || t == Tool::MagicEraser;
}

// Alt avec un outil de forme, en mode Forme et sans calque de forme actif : l'appui prélève la couleur de premier plan et le
// Fond de l'outil, là où un pixel se prélève (PhotoCraft #13245, #28276). Maj + Alt dessine toujours l'étoile et le trait
bool CanvasWidget::shapeAltPicks(QPointF pos, Qt::KeyboardModifiers mods) const
{
    const Tool t = tools_->tool;
    if (!(mods & Qt::AltModifier) || (mods & Qt::ControlModifier) || !ToolState::shapeTool(t)) return false;
    if ((mods & Qt::ShiftModifier) && (t == Tool::Star || t == Tool::Line)) return false;
    if (tools_->shape.mode != ToolState::ShapeMode::Shape || shapePaintsChannel()) return false;
    if (const img::Layer* l = session_->doc().activeLayer(); l && l->shape) return false;
    const QPointF d = toDoc(pos);
    return session_->pickColor({static_cast<int>(std::floor(d.x())), static_cast<int>(std::floor(d.y()))}, 1, tools_->eyedropperLayers).has_value();
}

// Aides du panneau Informations relevées dans PhotoCraft (panels/info.rs). Une aide vide
// laisse la place aux mesures. Le Zoom garde l'indication de l'appui pendant tout le geste.
QString CanvasWidget::infoHint() const
{
    if (const auto box = transformHint()) return *box;
    const Tool tool = tools_->tool;
    const bool shift = hintMods_.testFlag(Qt::ShiftModifier);
    const bool alt = hintMods_.testFlag(Qt::AltModifier);
    const bool ctrl = hintMods_.testFlag(Qt::ControlModifier);
    const bool overImage = hover_ && QRectF(session_->docRect()).contains(toDoc(lastPos_));
    const auto move = [this] {
        return tr("Faites glisser le calque ou la sélection. Maj et Alt modifient les options de déplacement.");
    };
    switch (tool) {
    case Tool::Brush:
        if (!hintMods_) return tr("Faites glisser pour peindre avec la couleur de premier plan. Maj, Alt et Ctrl modifient les options du pinceau.");
        if (alt && !ctrl && !shift) return tr("Cliquez pour choisir une nouvelle couleur de premier plan.");
        break;
    case Tool::MixerBrush:
        if (!hintMods_) return tr("Faites glisser pour peindre avec les couleurs chargées. Maj, Alt et Ctrl modifient les options du pinceau.");
        break;
    case Tool::Move: // au repos seulement (PhotoCraft #25469)
        if (!hintMods_ && !isTransforming()) return move();
        break;
    case Tool::SelectionBrush: // PhotoCraft #25439
        return tr("Cliquez et faites glisser pour marquer une zone avec le Pinceau de sélection. Maj, Alt et Ctrl modifient les options de sélection.");
    case Tool::Gradient:
        if (ctrl) return move();
        if (!hintMods_) return tr("Faites glisser pour appliquer un dégradé.");
        break;
    case Tool::RotateView:
        if (overImage && !alt && !ctrl && !spaceDown_ && drag_ != Drag::Pan)
            return tr("Faites glisser pour faire pivoter la vue. Maintenez Alt ou Ctrl pour accéder à d’autres options.");
        break;
    case Tool::Eyedropper: {
        const bool point = hover_ && samplerAt(lastPos_) >= 0;
        if ((drag_ == Drag::Sampler && pressMods_ == Qt::ControlModifier) || (point && hintMods_ == Qt::ControlModifier))
            return tr("Faites glisser pour déplacer l’échantillon de couleur.");
        if (ctrl) {
            if (shift && !alt) return tr("Faites glisser le calque ou la sélection par pas de 45°.");
            if (alt && !shift) return tr("Faites glisser pour déplacer le calque ou une copie de la sélection. Maj contraint par pas de 45°."); // PhotoCraft #17729
            return move();
        }
        if (shift) {
            if (alt && point) return tr("Cliquez pour supprimer l’échantillon de couleur.");
            if (!alt && (point || drag_ == Drag::Sampler)) return tr("Faites glisser l’échantillon pour le déplacer. Alt permet de le supprimer.");
            return tr("Cliquez pour placer un nouvel échantillon de couleur.");
        }
        if (alt) return tr("Cliquez pour choisir une nouvelle couleur d’arrière-plan.");
        return tr("Cliquez pour choisir une nouvelle couleur de premier plan. Maj, Alt et Ctrl donnent accès à d’autres options.");
    }
    case Tool::PolygonLasso:
        return tr("Cliquez pour placer les points de la sélection. Maj, Alt et Ctrl donnent accès à d’autres options.");
    case Tool::MagicWand: // PhotoCraft #27207
        return tr("Cliquez pour sélectionner les pixels voisins de couleur proche, ou faites glisser un contour de sélection pour le déplacer. Maj, Alt et Ctrl donnent accès à d’autres options.");
    case Tool::MagneticLasso:
        if (ctrl && !magnetic_) return move();
        if (shift && !alt && !ctrl) return tr("Maj ajoute à la sélection. Une fois le bouton relâché, Maj contraint le segment droit.");
        return tr("Cliquez pour poser le premier point d’ancrage. Maj, Alt et Ctrl donnent accès à d’autres options.");
    case Tool::Hand: // Comme pour le Zoom, l'indication de l'appui reste le temps du geste (PhotoCraft #28541)
        if (drag_ == Drag::Zoom || drag_ == Drag::Pan) return zoomPressHint_;
        if (!overImage) return {};
        if (alt) return !zoomLeast() ? tr("Zoom arrière") : QString();
        if (ctrl) return !zoomFull() ? tr("Cliquez pour agrandir l’affichage ou tracez un rectangle pour agrandir cette zone. Alt et Ctrl donnent accès à d’autres options.") : QString();
        return tr("Faites glisser pour déplacer la vue dans toutes les directions. Alt et Ctrl donnent accès à d’autres options.");
    case Tool::Zoom: {
        if (drag_ == Drag::Zoom || drag_ == Drag::Pan) return zoomPressHint_;
        if (ctrl && (!spaceDown_ || alt)) return {};
        const bool out = spaceDown_ ? alt : tools_->zoomOut != alt;
        if (overImage && spaceDown_ && !ctrl && !alt) return tr("Faites glisser pour déplacer la vue dans toutes les directions.");
        if (!overImage || (out ? zoomLeast() : zoomFull()))
            return tr("Cliquez ou faites glisser sur l’image pour l’agrandir. Choisissez le sens du zoom dans la barre d’options.");
        if (alt) return out ? tr("Zoom arrière") : tr("Zoom avant");
        if (out) return tr("Cliquez pour réduire l’affichage. Alt et Ctrl donnent accès à d’autres options.");
        return tr("Cliquez pour agrandir l’affichage ou tracez un rectangle pour agrandir cette zone. Alt et Ctrl donnent accès à d’autres options.");
    }
    case Tool::PerspectiveCrop: { // PhotoCraft #27203
        const QString space = QLatin1Char('\n') + tr("La barre d’espace donne accès aux outils de navigation.");
        if (!pquad_ && !pclicks_.empty()) return {};
        if (!pquad_ || pquadPart_ == -2)
            return tr("Tracez un cadre, ou cliquez ses quatre coins, pour choisir la zone à garder.") + QLatin1Char('\n') + tr("Maj, Alt et Ctrl donnent accès à d’autres options.");
        if (!hover_ && drag_ == Drag::None) return {};
        const int part = drag_ == Drag::None ? perspectivePartAt(lastPos_) : pquadPart_;
        if (part == PerspectiveMove) return tr("Faites glisser pour déplacer la zone de recadrage. Entrée recadre, Échap annule.") + space;
        if (part == PerspectiveTurn) return tr("Faites glisser pour faire pivoter la zone de recadrage. Entrée recadre, Échap annule.") + space;
        return tr("Faites glisser pour déformer la zone de recadrage. Entrée recadre, Échap annule.") + space;
    }
    case Tool::Type:
        if (text_) {
            if (tools_->textPrefs.escCommits) return tr("Cliquez hors du texte ou appuyez sur Échap pour valider. Ctrl + . annule la saisie.");
            return tr("Cliquez hors du texte pour valider. Échap ou Ctrl + . annule la saisie.");
        }
        return tr("La barre d’espace donne accès aux outils de navigation.");
    default: break;
    }
    return {};
}

// La Transformation manuelle dit comment elle se valide et ce que fait le glisser en cours (PhotoCraft #25382). La
// Déformation, l'échelle basée sur le contenu pendant un glisser et les autres glissers (un côté mis à l'échelle, un
// déplacement, le point de référence, Ctrl sur une poignée en mode libre) laissent l'aide de l'outil
std::optional<QString> CanvasWidget::transformHint() const
{
    if (!isTransforming()) return std::nullopt;
    const TransformState& t = tools_->transform;
    if (t.warp || t.puppet || t.perspective) return std::nullopt;
    const QString bar = QLatin1Char('\n') + tr("La barre d’espace donne accès aux outils de navigation.");
    if (t.contentAware) { // le déplacement ne s'annonce que là où un glisser déplace la boîte (PhotoCraft #30956)
        const bool held = drag_ == Drag::Transform;
        if (held && transformDragged_) return std::nullopt;
        const int part = held ? transformPart_ : hover_ && drag_ == Drag::None ? transformPartAt(lastPos_, hintMods_) : int(TransformRotate);
        if (part == TransformMove) return tr("Faites glisser pour déplacer la boîte. Entrée valide la transformation ; Échap l’annule.") + bar;
        if (part != TransformRotate) return std::nullopt;
    }
    if (drag_ != Drag::Transform || !transformDragged_) return tr("Entrée valide la transformation ; Échap l’annule.") + bar;
    using M = TransformMode;
    const bool handle = transformPart_ >= 0 && transformPart_ < 8, corner = handle && transformPart_ % 2 == 0;
    if ((transformPart_ == TransformRotate && transformMode_ != M::Scale && transformMode_ != M::Skew && transformMode_ != M::Distort) || (handle && transformMode_ == M::Rotate))
        return tr("Faites glisser pour faire pivoter la boîte. Entrée valide la transformation ; Échap l’annule.") + bar;
    if (handle && (transformMode_ == M::Skew || transformMode_ == M::Distort || transformMode_ == M::Perspective))
        return tr("Faites glisser pour incliner la boîte. Entrée valide la transformation ; Échap l’annule.") + bar;
    if (corner && !t.quad && !hintMods_.testFlag(Qt::ControlModifier))
        return tr("Faites glisser pour mettre la boîte à l’échelle depuis son coin. Entrée valide la transformation ; Échap l’annule.");
    return std::nullopt;
}

// Même flèche et même point actif pour les trois actions de l'outil Comptage.
static QCursor countCursor(bool hit, bool alt)
{
    if (!hit && alt) return QCursor(Qt::ArrowCursor);
    const auto marked = [](const QString& mark) {
        QPixmap icon(32, 32);
        icon.fill(Qt::transparent);
        QPainter p(&icon);
        for (const int offset : {1, 0}) {
            const QColor ink = offset ? Qt::black : Qt::white;
            p.drawPixmap(offset, offset, icons::pixmap(QStringLiteral("mouse-pointer-2"), 21, ink));
            p.drawPixmap(15 + offset, 15 + offset, icons::pixmap(mark, 16, ink));
        }
        p.end();
        return QCursor(icon, 3, 3);
    };
    static const QCursor add = marked(QStringLiteral("plus"));
    static const QCursor move = marked(QStringLiteral("move"));
    static const QCursor remove = marked(QStringLiteral("minus"));
    return hit ? (alt ? remove : move) : add;
}

// Au-dessus d'une sélection que le glisser déplacerait : une flèche et un petit rectangle en pointillés (PhotoCraft #12572)
static QCursor outlineCursor()
{
    static const QCursor made = [] {
        QPixmap icon(32, 32);
        icon.fill(Qt::transparent);
        QPainter p(&icon);
        for (const int offset : {1, 0}) {
            const QColor ink = offset ? Qt::black : Qt::white;
            p.drawPixmap(offset, offset, icons::pixmap(QStringLiteral("mouse-pointer-2"), 21, ink));
            QPen dashes(ink, 1);
            dashes.setDashPattern({2, 2});
            p.setPen(dashes);
            p.drawRect(QRectF(16.5 + offset, 18.5 + offset, 12, 9));
        }
        p.end();
        return QCursor(icon, 3, 3);
    }();
    return made;
}

bool CanvasWidget::overOutline(QPointF docPos, Qt::KeyboardModifiers mods) const
{
    if ((!outlineTool() && !lineMarquee()) || polygon_ || opFor(mods) != img::Mask::Op::Replace || !session_->doc().hasSelection()) return false;
    const img::Document& doc = session_->doc();
    int px = static_cast<int>(std::floor(docPos.x())), py = static_cast<int>(std::floor(docPos.y()));
    // À 100 %, un rectangle net de plus d'un pixel de large et de haut se prend un pixel plus à droite et plus bas, pour les
    // quatre outils de rectangle (PhotoCraft #18123, #33023)
    if (actualSize() && tools_->marquee())
        if (const img::Rect b = doc.selection().bounds(); b.w > 1 && b.h > 1 && doc.selection().sharpRect()) --px, --py;
    return doc.bounds().contains(px, py) && doc.selection().at(px, py) >= 128;
}

using paintcursors::Mark;

static Mark markOf(img::Mask::Op op)
{
    switch (op) {
    case img::Mask::Op::Add: return Mark::Add;
    case img::Mask::Op::Subtract: return Mark::Subtract;
    case img::Mask::Op::Intersect: return Mark::Intersect;
    default: return Mark::None;
    }
}

bool CanvasWidget::marksSelection() const
{
    switch (tools_->tool) {
    case Tool::SingleRowMarquee: case Tool::SingleColumnMarquee: case Tool::Patch: case Tool::ContentAwareMove: return true;
    default: return outlineTool();
    }
}

// Signe de l'opération qu'aura la forme tracée. Un tracé commencé garde celui de son appui. Avant lui, les touches passent
// devant le bouton de la barre d'options, et sans sélection rien ne se montre : il n'y a rien à combiner (PhotoCraft
// #16816, #18119 ; Maj + Alt sur Soustraire n'y a pas été relevé et garde le ×). La Pièce et le Déplacement basé sur le
// contenu montrent aussi l'opération sans sélection ; la Baguette magique ne montre que celle des touches (#16817)
int CanvasWidget::selectionMark() const
{
    const bool has = session_->doc().hasSelection(), shift = mods_ & Qt::ShiftModifier, alt = mods_ & Qt::AltModifier;
    // Alt sans sélection : rien à retirer, une nouvelle sélection (#1106)
    const auto resolved = [&](img::Mask::Op op) {
        const bool combines = op == img::Mask::Op::Subtract || op == img::Mask::Op::Intersect;
        return static_cast<int>(combines && !has && tools_->selectionOp == img::Mask::Op::Replace ? Mark::None : markOf(op));
    };
    if (polygon_ || drag_ == Drag::Lasso || drag_ == Drag::Marquee) return resolved(dragOp_);
    if (mods_ & Qt::ControlModifier) return static_cast<int>(Mark::None);
    if (tools_->tool == Tool::Patch || tools_->tool == Tool::ContentAwareMove) return resolved(opFor(mods_));
    if (!has && !(tools_->selectionOp == img::Mask::Op::Subtract && shift && alt)) return static_cast<int>(Mark::None);
    if (tools_->tool == Tool::MagicWand && !shift && !alt) return static_cast<int>(Mark::None);
    return static_cast<int>(markOf(opFor(mods_)));
}

// Curseurs des outils sans pointe, selon « Autres curseurs » (PhotoCraft) : l'icône de l'outil, sa flèche ou son signe en
// Standard, la croix ouverte en Précis. Les lassos et la Règle prennent alors la croix du système, comme les cadres de
// sélection et les formes, qui la gardent dans les deux cas. nullopt : le curseur habituel de l'outil
std::optional<QCursor> CanvasWidget::otherCursor(bool precise, Qt::KeyboardModifiers held) const
{
    const Tool tool = tools_->tool;
    const qreal ratio = devicePixelRatioF();
    const auto icon = [&] { return QLatin1String(toolInfo(tool).icon); };
    const bool ctrl = held & Qt::ControlModifier, alt = held & Qt::AltModifier;
    const auto lasso = [&](Tool shown, Mark mark) { return paintcursors::arrowWithIcon(QLatin1String(toolInfo(shown).icon), ratio, mark); };
    const auto selecting = [&] { return static_cast<Mark>(selectionMark()); };
    // La croix du système ne porte pas de signe : avec un signe, c'est la croix ouverte
    // Un outil de forme avec Ctrl : la flèche pleine de la Sélection de tracé, pendant tout son glisser (PhotoCraft #25464)
    if (pathLent_ || (drag_ == Drag::None && lendsPathSelection(held))) return precise ? paintcursors::cross(ratio) : paintcursors::arrow(false, ratio);
    // Sélection de tracé, Ctrl + Alt : la flèche creuse et son signe plus partout (PhotoCraft #27213)
    if (tool == Tool::PathSelection && ctrl && alt && !(held & Qt::ShiftModifier)) return precise ? paintcursors::cross(ratio) : paintcursors::arrow(true, ratio, Mark::Add);
    const auto cross = [&](Mark mark) { return mark == Mark::None ? QCursor(Qt::CrossCursor) : paintcursors::crossWithMark(mark, ratio); };
    // Ctrl prête la Sélection directe aux plumes : sa flèche creuse hors des tracés, la flèche du système sur une partie d'un tracé
    // ou pendant qu'un tracé se dessine (PhotoCraft #27211)
    const auto lentArrow = [&] {
        const auto over = [&](const img::Path* p) { return p && pathHit(*p, lastPos_, true).part >= 0; };
        const bool part = penSub_ >= 0 || !freeform_.empty() || drag_ == Drag::PathEdit || (showTargetPath_ && (over(currentPath()) || over(otherPath(held))));
        return part ? QCursor(Qt::ArrowCursor) : paintcursors::arrow(true, ratio);
    };
    switch (tool) {
    case Tool::Ruler: {
        // Alt sur une extrémité : la marque d'angle, là où un glisser ouvre le rapporteur (PhotoCraft #12037)
        const auto part = alt && drag_ == Drag::None ? rulerPartAt(lastPos_) : std::nullopt;
        const bool angle = part == RulerPart::Start || part == RulerPart::End;
        return precise ? QCursor(Qt::CrossCursor) : paintcursors::arrowWithIcon(angle ? QStringLiteral("angle") : QString(icon()), ratio);
    }
    case Tool::RectMarquee: case Tool::EllipseMarquee: case Tool::SingleRowMarquee: case Tool::SingleColumnMarquee: {
        const Mark mark = selecting();
        return cross(mark == Mark::Intersect && tool == Tool::RectMarquee && precise ? Mark::Star : mark);
    }
    case Tool::Lasso: {
        Mark mark = selecting();
        if (precise) return cross(mark == Mark::Intersect ? Mark::Star : mark);
        if (!polygon_) return lasso(tool, mark);
        // Segments droits, Alt tenu : l'icône du Lasso polygonal. Une nouvelle sélection tracée sur une autre montre le ×,
        // mais la remplace (PhotoCraft #19881)
        if (dragOp_ == img::Mask::Op::Replace && session_->doc().hasSelection()) mark = Mark::Intersect;
        return lasso(Tool::PolygonLasso, mark);
    }
    case Tool::PolygonLasso:
        // Alt + glisser trace à main levée : l'icône du Lasso, même au-dessus du premier point ; pas si le contour a commencé
        // avec Alt (PhotoCraft #20371)
        if (draft_.isDown() && !draft_.altStarted() && (mods_ & Qt::AltModifier)) {
            const Mark mark = selecting();
            return precise ? cross(mark == Mark::Intersect ? Mark::Star : mark) : lasso(Tool::Lasso, mark);
        }
        // Là où un clic fermerait le tracé, et partout avec Ctrl, même en Précis (PhotoCraft #20370)
        if (polygon_ && (ctrl || nearPolygonStart(lastPos_))) return lasso(tool, Mark::Close);
        return precise ? cross(selecting()) : lasso(tool, selecting());
    case Tool::MagneticLasso: {
        if (magnetic_ && (ctrl || nearMagneticStart(lastPos_))) return lasso(tool, Mark::Close);
        if (!precise) return lasso(!magnetic_ ? tool : magnetic_->freehand() ? Tool::Lasso : magnetic_->straight() ? Tool::PolygonLasso : tool, selecting());
        // La largeur de détection, à l'échelle de l'image ; au-delà de ce qu'un curseur du système peut montrer, la croix
        const int width = tools_->magnetic.width;
        if (width <= 1) return paintcursors::fourDots(ratio);
        const double radius = std::max(std::round(width * zoom_ * 2) / 2, 3.0);
        return (2 * radius + 7) * ratio > kMaxRingCursor ? paintcursors::cross(ratio) : paintcursors::circle(radius, ratio);
    }
    case Tool::Patch: case Tool::ContentAwareMove: {
        // Sur la sélection, qu'un appui déplace, la croix ouverte dans les deux cas
        const img::Document& doc = session_->doc();
        const QPointF at = toDoc(lastPos_);
        const int px = static_cast<int>(std::floor(at.x())), py = static_cast<int>(std::floor(at.y()));
        const bool drags = drag_ == Drag::Patch || (drag_ == Drag::None && hover_ && doc.hasSelection() && !(mods_ & (Qt::ShiftModifier | Qt::AltModifier)) &&
                                                    doc.bounds().contains(px, py) && doc.selection().at(px, py) > 0);
        const Mark mark = !drags ? selecting() : tool == Tool::Patch ? Mark::Arrow : Mark::None;
        if (mark != Mark::None) return paintcursors::crossWithMark(mark, ratio);
        return precise || drags ? paintcursors::cross(ratio) : paintcursors::arrowWithIcon(icon(), ratio);
    }
    case Tool::MagicWand: // l'étincelle de la baguette (PhotoCraft #16817)
        return precise ? paintcursors::cross(ratio) : paintcursors::iconAt(icon(), {15, 9}, ratio, selecting());
    case Tool::PaintBucket: // la pointe de la flèche : le pixel rempli (PhotoCraft #12539)
    case Tool::OutlineFill:
        return precise ? paintcursors::cross(ratio) : paintcursors::arrowWithIcon(icon(), ratio);
    case Tool::Pen: case Tool::CurvaturePen: {
        if (precise) return paintcursors::cross(ratio);
        if (ctrl && !alt) return lentArrow();
        const bool idle = hover_ && drag_ == Drag::None && !ctrl;
        if (idle && penHandleAt(lastPos_, held).part > 0) // Alt y saisit la tangente : le signe de la Conversion de point
            return paintcursors::iconAt(QLatin1String(toolInfo(Tool::ConvertPoint).icon), {12, 9}, ratio);
        const Mark mark = idle && penClosesAt(lastPos_) ? Mark::Close : idle && penEndAt(lastPos_, held).part == 0 ? Mark::Continue : Mark::None;
        // La pointe de la plume ; l'icône de la Plume de courbure n'en a pas : le nœud de départ de sa courbe
        return paintcursors::iconAt(icon(), tool == Tool::Pen ? QPointF(2.3, 2.3) : QPointF(5, 19), ratio, mark);
    }
    case Tool::FreeformPen:
        if (precise) return paintcursors::cross(ratio);
        if (hover_ && freeform_.empty() && freeformEndAt(lastPos_, held).part == 0) return paintcursors::iconAt(icon(), {2.2, 21.8}, ratio, Mark::Continue);
        if (ctrl && !alt) return lentArrow();
        if (ctrl || alt) return QCursor(Qt::ArrowCursor);
        return paintcursors::iconAt(icon(), {2.2, 21.8}, ratio);
    case Tool::ConvertPoint:
        if (precise) return paintcursors::cross(ratio);
        return ctrl ? paintcursors::arrow(false, ratio) : paintcursors::iconAt(icon(), {12, 9}, ratio);
    case Tool::AddAnchorPoint: case Tool::DeleteAnchorPoint: {
        // La plume et + sur un segment, la plume et − sur un point montré ; ailleurs la flèche, creuse sans tracé à modifier.
        // Alt : l'Ajout prend tout le sous-tracé, la Suppression ajoute sur un segment (PhotoCraft #12709, #12729, #12770)
        if (precise) return paintcursors::cross(ratio);
        const bool removes = tool == Tool::DeleteAnchorPoint;
        if (ctrl) return paintcursors::arrow(false, ratio);
        const img::Path* work = otherPath(mods_);
        const bool away = session_->editedPath() == Session::kLayerPath && shapePutAway();
        if ((away || !currentPath()) && !work) return paintcursors::arrow(removes, ratio);
        int part = !away && hover_ && drag_ == Drag::None ? pathHit(lastPos_, false).part : -1;
        if (part < 0 && work && hover_ && drag_ == Drag::None) part = pathHit(*work, lastPos_, false).part;
        const auto pen = [&](Mark mark) { return paintcursors::iconAt(QLatin1String(toolInfo(Tool::Pen).icon), {2.3, 2.3}, ratio, mark); };
        if (removes && part == 0) return alt ? paintcursors::arrow(true, ratio) : anchorsHidden_ == session_->activePath() || (shapeUndrawn() && pathHit(lastPos_, false).part == 0) ? paintcursors::arrow(false, ratio) : pen(Mark::Subtract);
        if (part == 4 && alt == removes) return pen(Mark::Add);
        return alt ? paintcursors::arrowWithMark(Mark::Add, ratio) : paintcursors::arrow(false, ratio);
    }
    case Tool::PathSelection: // creuse ; pleine avec Alt sur un composant, qu'un glisser copierait (PhotoCraft #13295)
        if (precise) return paintcursors::cross(ratio);
        return paintcursors::arrow(!(alt && !ctrl && hover_ && (componentAt(lastPos_).part >= 0 || shapeLayerAt(toDoc(lastPos_)) >= 0)), ratio);
    case Tool::DirectSelection: // creuse ; pleine avec Ctrl (PhotoCraft #13220)
        return precise ? paintcursors::cross(ratio) : paintcursors::arrow(!ctrl, ratio);
    case Tool::MagicEraser: // le bout de la gomme (PhotoCraft #12001)
        return precise ? paintcursors::cross(ratio) : paintcursors::iconAt(icon(), {4.6, 18.4}, ratio);
    case Tool::Note:
        return precise ? paintcursors::cross(ratio) : paintcursors::noteSheet(ratio);
    case Tool::ObjectSelection: // seul le bouton de la barre d'options montre son signe, pas les touches (PhotoCraft #12853, #12865)
        if (const Mark mark = markOf(tools_->selectionOp); mark != Mark::None) return paintcursors::crossWithMark(mark, ratio);
        return precise ? paintcursors::cross(ratio) : paintcursors::objectSelection(ratio);
    case Tool::AdjustmentBrush: // « Choisir un objet » : le curseur de Sélection d'objet (PhotoCraft #17619)
        if (!tools_->adjustmentBrush.chooseObject) return std::nullopt;
        return precise ? paintcursors::cross(ratio) : paintcursors::objectSelection(ratio);
    case Tool::Eyedropper: // en Précis, la cible de prélèvement, que Verr. maj n'enlève pas (PhotoCraft #28262)
        if (precise || extras_.prefs.otherCursors == 1) return paintcursors::sampleTarget(ratio);
        // Maj : le clic pose un échantillon, au centre de la croix ; avec Alt sur l'un d'eux, il l'enlève (PhotoCraft #11748,
        // #17570, #22807)
        if (!(held & Qt::ShiftModifier) || ctrl) return std::nullopt;
        if (alt && drag_ == Drag::None && samplerAt(lastPos_) >= 0) return paintcursors::arrowWithIcon(QStringLiteral("scissors"), ratio);
        return QCursor(icons::pixmap(QStringLiteral("crosshair"), 22, Qt::white), 11, 11);
    case Tool::Slice: // la pointe de la lame, même avec Maj ou Alt ; la croix avec Ctrl et pendant un glisser, la flèche quand les
        // tranches sont verrouillées ; la croix aussi quand le calque actif, ou un groupe qui le tient, a Tout verrouiller
        // (PhotoCraft #26608)
        if (session_->slicesLocked()) return QCursor(Qt::ArrowCursor);
        if (const img::Layer* l = session_->doc().activeLayer(); l && (l->allLocks() & img::LockAll)) return paintcursors::cross(ratio);
        if (precise || ctrl || drag_ != Drag::None) return paintcursors::cross(ratio);
        return paintcursors::iconAt(QStringLiteral("slice-knife"), {3, 21}, ratio);
    case Tool::ColorSampler: case Tool::RedEye:
        if (precise) return paintcursors::cross(ratio);
        if (tool == Tool::ColorSampler && alt && !ctrl && drag_ == Drag::None && samplerAt(lastPos_) >= 0) return paintcursors::arrowWithIcon(QStringLiteral("scissors"), ratio);
        return std::nullopt;
    default: return std::nullopt;
    }
}

// Outils dont le curseur dépend de ce qui est sous le pointeur
bool CanvasWidget::otherCursorFollows() const
{
    switch (tools_->tool) {
    case Tool::Eyedropper: case Tool::ColorSampler: // les ciseaux sur un échantillon
    case Tool::Patch: case Tool::ContentAwareMove: case Tool::FreeformPen: case Tool::PathSelection: case Tool::DeleteAnchorPoint:
    case Tool::AddAnchorPoint: case Tool::Pen: case Tool::CurvaturePen: case Tool::SingleRowMarquee: case Tool::SingleColumnMarquee:
    case Tool::PaintBucket: // Maj hors de l'image
    case Tool::Ruler: // Alt sur une extrémité
        return true;
    default: return false;
    }
}

// Remplacement de couleur sur un calque de pixels lui-même tout verrouillé : l'interdiction ne se montre que sur l'image, à
// côté la flèche simple (PhotoCraft #27166)
static bool replacesBesideImage(const img::Document& d, const ToolState& tools, bool gray, QPointF at)
{
    const img::Layer* l = d.activeLayer();
    return tools.tool == Tool::ColorReplacement && !gray && l && l->hasPixels() && !l->text && !l->shape && !l->smart && (l->locks & img::LockAll) &&
           (at.x() < 0 || at.y() < 0 || at.x() >= d.width() || at.y() >= d.height());
}

// Pot de peinture, Maj + clic hors de l'image, sans sélection : la zone de travail prend la couleur de premier plan (PhotoCraft #12534)
bool CanvasWidget::bucketsPasteboard(QPointF pos, Qt::KeyboardModifiers mods) const
{
    const QPointF d = toDoc(pos);
    return tools_->tool == Tool::PaintBucket && mods == Qt::ShiftModifier && !isTransforming() && !session_->doc().hasSelection() &&
           !session_->docRect().contains(QPoint(qFloor(d.x()), qFloor(d.y())));
}

void CanvasWidget::updateCursorShape()
{
    brushPointer_ = false;
    quickMove_ = quickShowsMove();
    const Qt::KeyboardModifiers held = QGuiApplication::queryKeyboardModifiers();
    // Autres curseurs : Précis donne la croix aux outils qui montrent leur icône ; Verr. maj inverse le réglage (PhotoCraft)
    const bool precise = (extras_.prefs.otherCursors == 1) != CapsLock::instance().on();
    const auto zoomCursor = [this](bool out) {
        setCursor(QCursor(icons::pixmap(out ? QStringLiteral("zoom-out") : QStringLiteral("zoom-in"), 22, Qt::white), 9, 9));
    };
    if (compare_ && drag_ == Drag::None && !spaceDown_ && (compareDrag_ || compareLineAt(viewRotation().map(lastPos_)))) setCursor(compare_->view == CompareView::TopBottom ? Qt::SplitVCursor : Qt::SplitHCursor);
    else if (drag_ == Drag::Pan) setCursor(Qt::OpenHandCursor); // la main reste ouverte (PhotoCraft #27168)
    else if (drag_ == Drag::Zoom) zoomCursor(zoomOutGesture_);
    else if (drag_ == Drag::RulerZero) setCursor(Qt::CrossCursor);
    // Ctrl + Espace : zoom avant ; Alt + Espace (ou Ctrl + Alt + Espace) : zoom arrière, comme dans Photoshop
    else if ((spaceDown_ || tools_->tool == Tool::Hand) && (held & (Qt::ControlModifier | Qt::AltModifier))) zoomCursor(bool(held & Qt::AltModifier));
    else if (spaceDown_ || tools_->tool == Tool::Hand) setCursor(Qt::OpenHandCursor);
    else if (drag_ == Drag::None && !isTransforming() && (altPicks(tools_->tool, held) || shapeAltPicks(lastPos_, held) ||
             // Alt + clic y prélève aussi une couleur (PhotoCraft #20043, #31615)
             (tools_->tool == Tool::AdjustmentBrush && (held & Qt::AltModifier) && !(held & Qt::ControlModifier)))) {
        if ((held & Qt::ShiftModifier) && !ToolState::shapeTool(tools_->tool)) setCursor(QCursor(icons::pixmap(QStringLiteral("crosshair"), 22, Qt::white), 11, 11));
        // Précis choisi dans les préférences : la cible de la Pipette ; la croix quand c'est Verr. maj (PhotoCraft #28263)
        else if (precise) setCursor(extras_.prefs.otherCursors == 1 ? paintcursors::sampleTarget(devicePixelRatioF()) : paintcursors::cross(devicePixelRatioF()));
        else setCursor(QCursor(icons::pixmap(QStringLiteral("pipette"), 22, Qt::white), 2, 20));
    } else if (isPuppetWarping()) {
        if (drag_ == Drag::None) setCursor(puppetCursor(lastPos_));
    } else if (isPerspectiveWarping()) {
        if (drag_ == Drag::None) setCursor(perspectiveHandleAt(lastPos_).first >= 0 ? Qt::SizeAllCursor : Qt::CrossCursor);
    } else if (isTransforming()) {
        // Dans la boîte, au repos et sans touche : la flèche noire (PhotoCraft #28312)
        if (const int part = hover_ ? transformPartAt(lastPos_, held) : int(TransformMove); drag_ == Drag::None)
            setCursor(part == TransformMove && !tools_->transform.warp && held == Qt::NoModifier ? paintcursors::arrow(false, devicePixelRatioF()) : transformCursor(part, held));
    } else if (camBox_) {
        if (drag_ == Drag::None) setCursor(contentMoveCursor(lastPos_));
    } else if (const auto shape = drag_ == Drag::ShapeBox || (drag_ == Drag::None && hover_ && !(held & Qt::ControlModifier)) ? shapeBoxCursor(lastPos_) : std::nullopt) setCursor(*shape);
    else if (moveShowsArrow()) setCursor(Qt::ArrowCursor);
    // Pendant un glisser, la pointe de flèche seule, quelles que soient les touches : creuse pour le calque qui était déjà
    // actif et pour les pixels sélectionnés, pleine pour un calque que la Sélection automatique vient de prendre (PhotoCraft #18160)
    else if (drag_ == Drag::MoveLayer || drag_ == Drag::MoveSelected) setCursor(paintcursors::arrow(!movePicked_, devicePixelRatioF()));
    else if (drag_ == Drag::BackgroundMove) setCursor(Qt::ArrowCursor);
    // Alt : un glisser copierait le calque, les pixels ou le plan de l'étiquette
    else if (tools_->tool == Tool::Move && (held & Qt::AltModifier) && (drag_ == Drag::None || drag_ == Drag::LayerMarquee)) setCursor(Qt::DragCopyCursor);
    else if (moveShowsHead(held)) setCursor(paintcursors::arrow(false, devicePixelRatioF()));
    else if (const auto stand = tools_->tool != Tool::Move && drag_ == Drag::None && moveStandIn(held) ? standInCursor(precise, held) : std::nullopt) setCursor(*stand);
    else if (tools_->tool == Tool::Move)
        setCursor(paintcursors::arrowWithIcon(QLatin1String(toolInfo(Tool::Move).icon), devicePixelRatioF())); // la pointe de la flèche vise (PhotoCraft #16819)
    else if (tools_->tool == Tool::Count) {
        // Pendant le glisser, le pointeur garde le sens de l'appui
        const bool held = drag_ == Drag::Count;
        setCursor(countCursor(held ? countDrag_.first >= 0 : countAt(lastPos_).has_value(), !held && (mods_ & Qt::AltModifier)));
    }
    else if (tools_->tool == Tool::Artboard) artboardCursor(lastPos_);
    else if (tools_->tool == Tool::Frame) frameCursor(lastPos_);
    else if (tools_->tool == Tool::PerspectiveCrop && drag_ == Drag::None) perspectiveCursor(lastPos_);
    else if (tools_->tool == Tool::Crop && drag_ == Drag::None) {
        // Flèche selon la poignée survolée, main dans le cadre, croix en dehors
        const int part = hover_ ? cropPartAt(lastPos_) : CropNew;
        const bool line = cropTurns() && (tools_->crop.straighten || (held & Qt::ControlModifier));
        if (part == CropTurn && !line) setCursor(QCursor(icons::pixmap(QStringLiteral("rotate-cw"), 20, Qt::white), 10, 10));
        else if (part == CropMove && !line) setCursor(Qt::SizeAllCursor);
        else if (line) setCursor(Qt::CrossCursor);
        else if (part >= 8) setCursor(precise ? paintcursors::cross(devicePixelRatioF()) : paintcursors::crossWithIcon(QLatin1String(toolInfo(Tool::Crop).icon), devicePixelRatioF()));
        else setCursor(resizeShape(QTransform().rotate(cropFrame().angle).map(handleDirection(part))));
    } else if (tools_->tool == Tool::Crop) {
        // pendant le glissement, le curseur ne change pas
    }
    // Pendant le glisser du contour, les rectangles et ellipses de sélection montrent la flèche seule (PhotoCraft #18122)
    else if (drag_ == Drag::MoveOutline && (tools_->tool == Tool::RectMarquee || tools_->tool == Tool::EllipseMarquee)) setCursor(Qt::ArrowCursor);
    // Le Lasso, la flèche noire, quelles que soient les touches (PhotoCraft #19884)
    else if (drag_ == Drag::MoveOutline && tools_->tool == Tool::Lasso) setCursor(paintcursors::arrow(false, devicePixelRatioF()));
    else if (drag_ == Drag::MoveOutline || (drag_ == Drag::None && hover_ && overOutline(toDoc(lastPos_), mods_))) setCursor(outlineCursor());
    // Alt du Pinceau mélangeur charge la forme : la cible de prélèvement, ou la croix, même sur un calque refusé (PhotoCraft)
    else if (tools_->tool == Tool::MixerBrush && drag_ == Drag::None && (held & Qt::AltModifier) && !(held & Qt::ControlModifier))
        setCursor(precise ? paintcursors::cross(devicePixelRatioF()) : paintcursors::sampleTarget(devicePixelRatioF()));
    else if (quickMove_) setCursor(outlineCursor());
    else if (!bucketsPasteboard(lastPos_, held) && paintCursorBlocked()) setCursor(replacesBesideImage(session_->doc(), *tools_, session_->grayTarget(), toDoc(lastPos_)) ? Qt::ArrowCursor : Qt::ForbiddenCursor);
    else if (const auto own = otherCursor(precise, held)) setCursor(*own);
    else if (tools_->tool == Tool::Eyedropper) setCursor(QCursor(icons::pixmap(QStringLiteral("pipette"), 22, Qt::white), 2, 20));
    else if (tools_->tool == Tool::ColorSampler) setCursor(QCursor(icons::pixmap(QStringLiteral("crosshair"), 22, Qt::white), 11, 11));
    else if (tools_->tool == Tool::RedEye) {
        // Petite croix, point actif en son centre, et un œil en bas à droite (PhotoCraft 21c98cc96e, #12578)
        QPixmap both(28, 28);
        both.fill(Qt::transparent);
        QPainter p(&both);
        p.drawPixmap(0, 0, icons::pixmap(QStringLiteral("crosshair"), 14, Qt::white));
        p.drawPixmap(13, 13, icons::pixmap(QStringLiteral("eye"), 14, Qt::white));
        p.end();
        setCursor(QCursor(both, 7, 7));
    }
    else if (tools_->tool == Tool::RotateView) setCursor(QCursor(icons::pixmap(QStringLiteral("rotate-cw"), 22, Qt::white), 11, 11));
    else if (tools_->tool == Tool::Zoom) zoomCursor(tools_->zoomOut != bool(held & Qt::AltModifier));
    else if (ToolState::typeTool(tools_->tool)) setCursor(typeCursor(lastPos_));
    else if (tools_->tool == Tool::SliceSelect) { // la flèche et un petit couteau (PhotoCraft #26587)
        const bool free = drag_ == Drag::None;
        const int handle = session_->slicesLocked() ? -1 : free ? sliceHandleAt(lastPos_) : sliceDrag_ == SliceDrag::Resize ? sliceHandle_ : -1;
        const auto chosen = [&] {
            const QPointF at = toDoc(lastPos_);
            return std::ranges::any_of(session_->selectedSlices(), [&](uint32_t id) {
                const img::Slice* s = session_->slice(id);
                return s && QRectF(toQRect(s->rect)).contains(at);
            });
        };
        if (handle >= 0) setCursor(resizeShape(handleDirection(handle)));
        else if (precise) setCursor(Qt::ArrowCursor);
        else setCursor(paintcursors::arrowWithIcon(QStringLiteral("slice"), devicePixelRatioF(), free && (held & Qt::AltModifier) && chosen() ? Mark::Add : Mark::None));
    }
    else if (tools_->tool == Tool::Gradient && drag_ == Drag::None) setCursor(liveCursor(lastPos_));
    else if (showsBrush()) {
        brushPointer_ = true;
        ringKey_ = {};
        syncBrushPointer(lastPos_);
    } else setCursor(Qt::CrossCursor);
}

void CanvasWidget::endPatchDrag()
{
    drag_ = Drag::None;
    patchOffset_ = {};
    contentMoveDrag_ = {};
    session_->endContentMovePreview();
    update();
}

bool CanvasWidget::cancelFrameGesture()
{
    if (drag_ == Drag::Crop) {
        crop_ = cropStart_;
        cropEdited_ = cropStartEdited_;
        cropShift_ = cropStartShift_;
    } else if (drag_ == Drag::Perspective) {
        if (pquadPart_ >= 0) pquad_ = pquadStart_;
        else pquad_.reset();
        pquadPart_ = -1;
    } else {
        return false;
    }
    drag_ = Drag::None;
    updateCursorShape();
    update();
    emit transformChanged();
    return true;
}

// Les copies d'un glisser avec Alt, en dernier et seules choisies, s'en vont
static void dropCopies(img::Path& path, const std::set<std::pair<int, int>>& chosen)
{
    std::set<int> copies;
    for (const auto& [si, ki] : chosen) copies.insert(si);
    path.subpaths.resize(path.subpaths.size() - std::min(copies.size(), path.subpaths.size()));
}

// Seuls des points déjà là ont bougé : aucun d'ajouté ni de retiré
static bool samePoints(const img::Path& a, const img::Path& b)
{
    return std::ranges::equal(a.subpaths, b.subpaths, {}, [](const img::Subpath& s) { return s.knots.size(); }, [](const img::Subpath& s) { return s.knots.size(); });
}

// Échap, bouton tenu : la tranche, le repère ou les points du tracé reviennent où ils étaient, une tranche ou un repère neufs ne
// se font pas (PhotoCraft, ToolHost::cancel). Un point que la Plume vient de poser le reste
bool CanvasWidget::cancelHandleGesture()
{
    if (drag_ == Drag::Slice) {
        if (sliceDrag_ != SliceDrag::Create && sliceMoved_) session_->restoreSlices(std::exchange(sliceBefore_, {}));
        sliceDrag_ = SliceDrag::None;
        sliceMoved_ = false;
    } else if (drag_ == Drag::Guide) {
        if (guideDrag_ >= 0 && guideMoved_) session_->moveGuide(guideDrag_, guideFrom_, QString());
        guideDrag_ = -1;
        guideMoved_ = false;
    } else if (drag_ == Drag::PathMarquee) {
        session_->editPath(pathMarqueeTarget_);
        pathSel_ = pathMarqueeBase_;
        pathMissed_ = false;
        emit pathSelectionChanged();
    } else if (drag_ == Drag::PathEdit && !pathNewKnot_ && !pathOutOnly_ && !pathAdded_ && !pathRetract_ && !pathClosing_ && !pathConverted_) {
        if (img::Path* p = currentPath(); p && pathMoved_) {
            if (!samePoints(*p, pathStart_)) return false;
            *p = pathStart_;
            if (pathCopied_) {
                dropCopies(*p, pathSel_);
                pathSel_ = pathBefore_;
            }
            session_->pathEdited(pathLabel_, false);
        }
        pathMoved_ = pathCopied_ = pathStill_ = pathDuplicate_ = pathLiveAsk_ = false;
        showAlignmentGuides({}, false);
        letTypePathGo();
        emit pathSelectionChanged();
    } else if (drag_ == Drag::ObjectSelect || drag_ == Drag::RedEye || (drag_ == Drag::Zoom && zoomGesture_ == ZoomGesture::Marquee)
               || (drag_ == Drag::Shape && ToolState::shapeTool(tools_->tool))) {
        showAlignmentGuides({}, false); // le rectangle, le contour ou la forme s'en va sans rien faire
    } else if (drag_ == Drag::Transform && isTransforming() && !frameTransform_) { // la boîte reste ouverte, comme à l'appui (PhotoCraft)
        tools_->transform = transformStart_;
        warpToggle_ = transformDragged_ = false;
        warpMarquee_.reset();
        heldNotice_ = 0;
        showAlignmentGuides({}, false);
        drag_ = Drag::None;
        updateCursorShape();
        update();
        emit transformChanged();
        return true;
    } else {
        return false;
    }
    drag_ = Drag::None;
    updateCursorShape();
    update();
    return true;
}

// Échap, bouton tenu, abandonne le geste sans rien valider : les calques, les pixels ou la sélection reviennent à leur place, la
// copie d'Alt s'en va, le rectangle ou l'ellipse de sélection s'efface (PhotoCraft, ToolHost::cancel)
bool CanvasWidget::cancelMoveGesture()
{
    if (drag_ == Drag::Marquee) {
        cancelToolGesture();
        return true;
    }
    if (drag_ == Drag::MoveOutline) {
        session_->moveOutlineTo(std::exchange(outlineStart_, {}), 0, 0);
    } else if (drag_ == Drag::MoveLayer && lockedDrag_ != LockedDrag::None) {
        lockedDrag_ = LockedDrag::None;
    } else if (drag_ == Drag::MoveLayer || drag_ == Drag::MoveSelected || drag_ == Drag::BackgroundMove) {
        abandonLayerDrag();
        return true;
    } else return false;
    drag_ = Drag::None;
    moved_ = {};
    outlineDragged_ = false;
    updateCursorShape();
    update();
    return true;
}

// Un autre outil choisi bouton tenu (sa lettre) abandonne le geste, sans rien valider (PhotoCraft #9223, tool_changed)
void CanvasWidget::cancelToolGesture()
{
    if (cancelFrameGesture()) return;
    if (drag_ == Drag::LayerMarquee) return endLayerMarquee();
    if (drag_ != Drag::Marquee) return;
    drag_ = Drag::None;
    outlineGesture_.reset();
    showAlignmentGuides({}, false);
    updateCursorShape();
    update();
}

void CanvasWidget::toolChanged()
{
    emit infoHintChanged();
    if (drag_ == Drag::Patch) endPatchDrag();
    if (!freeform_.empty() && (tools_->tool != Tool::FreeformPen || tools_->penMagnetic || tools_->penShape != freeformShape_))
        cancelFreeform();
    if (drag_ == Drag::SelectBrush && tools_->tool != Tool::SelectionBrush) {
        selectBrushStroke_.reset();
        path_.clear();
        drag_ = Drag::None;
    }
    tools_->typePathMoves = false;
    const auto finder = qScopeGuard([this] { syncObjectFinder(); });
    if (tools_->tool == Tool::SelectionBrush && !session_->transformingSelection()) antsTimer_.stop();
    else if (!ants_.empty() && !antsTimer_.isActive()) antsTimer_.start();
    if (drag_ == Drag::FrameEdit) cancelFrameDrag();
    if (drag_ == Drag::Artboard) drag_ = Drag::None;
    shapeBoxCancel();
    textPathCancel();
    if (tools_->tool != Tool::PathSelection && tools_->tool != Tool::DirectSelection) textPathHeld_.reset();
    lentPathCancel();
    if (tools_->tool != Tool::Pen && tools_->tool != Tool::CurvaturePen) endPath(); // changer d'outil finit le tracé en cours
    if (!ToolState::pathTool(tools_->tool) && session_->editedPath() != session_->activePath()) {
        pathSel_.clear();
        session_->editPath(-1);
    }
    if (tools_->tool != anchorsHiddenTool_) anchorsHidden_ = -1;
    trackDrawnShape();
    if (!shapePutAway()) shapeAway_ = 0;
    session_->endNudges();
    if (text_) commitText(false); // changer d'outil valide le texte en cours, comme dans Photoshop
    if (tools_->tool != Tool::ContentAwareMove) cancelContentMoveBox(); // un autre outil abandonne la boîte (PhotoCraft)
    removeLive();
    session_->setMaskTint(tools_->tool == Tool::AdjustmentBrush && tools_->adjustmentBrush.overlay);
    if (tools_->tool != Tool::Crop) {
        cropOutside_.reset();
        cropHiddenAt_ = {};
        cropEdited_ = false; // la fenêtre a déjà appliqué le cadre en cours
        cropSteps_ = {std::nullopt}, cropStep_ = 0;
        tools_->crop.straighten = false;
    } else {
        setViewAngle(0);
        emit cropMoved(); // la roue dentée peut avoir changé de mode
    }
    if (tools_->tool != Tool::PerspectiveCrop) {
        pquad_.reset();
        pclicks_.clear();
    }
    if ((polygon_ || draft_.isOpen()) && (tools_->tool != polygonTool_ || (polygonTool_ == Tool::FreeformPen && !tools_->penMagnetic) ||
                     (polygonTool_ == Tool::OutlineFill && tools_->outlineFill.shape != OutlineFillSettings::Shape::Freehand))) cancelPolygon();
    if (outlineGesture_ && (tools_->tool != Tool::OutlineFill || *outlineGesture_ != tools_->outlineFill.shape)) {
        drag_ = Drag::None;
        outlineGesture_.reset();
        path_.clear();
    }
    updateCursorShape();
    update();
}

// ---------------------------------------------------------------- zoom

void CanvasWidget::zoomTo(double zoom, QPointF anchor)
{
    if (birdsEye_) return;
    zoom = boundedZoom(zoom);
    if (qFuzzyCompare(zoom, zoom_)) return;
    followSize();
    // Le décalage d'aperçu grandit lui aussi avec le zoom. Garder sous le pointeur
    // le point de l'image déjà redressée, comme pour le document sans recadrage.
    const QPointF docPoint = toDoc(anchor);
    if (cropPending() && !tools_->crop.classic) offset_ += cropPreviewPoint(crop_, cropShift_, docPoint) * (zoom_ - zoom);
    else offset_ = anchor - docPoint * zoom;
    zoom_ = zoom;
    update();
    emit zoomChanged(zoom_);
    emit viewChanged();
}

// Hors de l'image, le point le plus proche de l'image : quelques crans sur le plan de travail la feraient sinon sortir de la vue
// (PhotoCraft #3720)
QPointF CanvasWidget::wheelAnchor(QPointF pos) const
{
    if (cropPending()) return pos;
    const QPointF at = toDoc(pos), nearest(std::clamp(at.x(), 0.0, double(session_->doc().width())), std::clamp(at.y(), 0.0, double(session_->doc().height())));
    return nearest == at ? pos : fromDoc(nearest);
}

namespace {
// Paliers de zoom de Photoshop, de 0,1 % à 12800 % (mesurés par craft-libs sur Photoshop 25.4)
constexpr double kZoomStops[] = {0.001, 0.002, 0.003, 0.004, 0.005, 0.007, 0.01, 0.015, 0.02, 0.03, 0.04, 0.05, 0.0625, 1.0 / 12, 0.125, 1.0 / 6, 0.25,
                                 1.0 / 3, 0.5, 2.0 / 3, 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 32, 64, 128};
} // namespace

// Le petit côté du document garde deux pixels à l'écran, entre 0,1 % et 50 %
double CanvasWidget::minZoom() const
{
    const int side = std::min(session_->doc().width(), session_->doc().height());
    return side > 0 ? std::clamp(2.0 / side, kMinZoom, 0.5) : kMinZoom;
}

double CanvasWidget::maxZoom() { return kMaxZoom; }

double CanvasWidget::boundedZoom(double zoom) const
{
    return screenzoom::scale(std::clamp(screenzoom::shown(zoom, *this), minZoom(), kMaxZoom), *this);
}

QPointF CanvasWidget::onScreenPixel(QPointF p) const
{
    // À une densité fractionnaire, le coin de la vue peut tomber entre deux pixels de la fenêtre ; la vue OpenGL a les siens
    const double ratio = devicePixelRatioF();
    const QPointF corner = gl_ ? -QPointF(gl_->pos()) : QPointF(mapTo(window(), QPoint()));
    const QPointF at = (p + corner) * ratio;
    return QPointF(std::round(at.x()), std::round(at.y())) / ratio - corner;
}

// Sur un écran d'une autre densité, le pourcentage montré et le milieu de la vue restent ; un ajustement d'ouverture que rien
// n'a encore changé est refait
void CanvasWidget::followDensity()
{
    const double before = std::exchange(density_, devicePixelRatioF());
    if (before <= 0 || before == density_ || fitPending_) return;
    const bool opening = openFit_ && zoom_ == openFit_->zoom;
    const QPointF middle = toDoc(QRectF(viewRect()).center());
    zoom_ *= before / density_;
    if (birdsEye_) birdsEye_->zoom *= before / density_;
    offset_ = QRectF(viewRect()).center() - middle * zoom_;
    if (opening) openFit();
    if (openFit_) openFit_->zoom = zoom_, openFit_->centre = viewCentre();
    update();
    emit zoomChanged(zoom_);
    emit viewChanged();
}

double CanvasWidget::nextZoomStop(double zoom, bool in)
{
    if (in) {
        for (double z : kZoomStops)
            if (z > zoom * 1.001) return z; // à un millième près, il y est déjà
        return kMaxZoom;
    }
    for (auto it = std::rbegin(kZoomStops); it != std::rend(kZoomStops); ++it)
        if (*it < zoom * 0.999) return *it;
    return kMinZoom;
}

bool CanvasWidget::zoomFull() const
{
    return shownZoom() >= kMaxZoom * (1 - 1e-6);
}

bool CanvasWidget::zoomLeast() const
{
    return shownZoom() <= minZoom() * (1 + 1e-6);
}

void CanvasWidget::zoomStep(bool in, QPointF anchor)
{
    zoomToShown(nextZoomStop(shownZoom(), in), anchor);
}

void CanvasWidget::zoomStep(bool in)
{
    zoomStep(in, hover_ ? lastPos_ : QPointF(viewRect().center()));
}

void CanvasWidget::fillScreen()
{
    // Photoshop « Plein écran » : le plus petit zoom où l'image couvre toute la vue, centrée
    const img::Document& doc = session_->doc();
    if (doc.width() <= 0 || doc.height() <= 0) return;
    followSize();
    // Les quatre coins de la vue doivent entrer dans l’image après la rotation inverse.
    const QRectF open = openArea();
    const QSizeF extent = viewRotation().inverted().mapRect(open).size();
    zoom_ = boundedZoom(std::max(extent.width() / doc.width(), extent.height() / doc.height()));
    offset_ = unrotate(open.center()) - QPointF(doc.width(), doc.height()) * (zoom_ / 2);
    if (!viewTransformed()) offset_ = onScreenPixel(offset_);
    update();
    emit zoomChanged(zoom_);
    emit viewChanged();
}

void CanvasWidget::scrollBy(QPointF docDelta)
{
    offset_ += docDelta * zoom_;
    update();
    emit viewChanged();
}

void CanvasWidget::panBy(QPointF screenDelta)
{
    const QPointF c = QRectF(viewRect()).center();
    QPointF delta = unrotate(c + screenDelta) - unrotate(c);
    // Le déplacement de la vue emporte le pivot du recadrage avec l'image.
    if (cropPending() && !tools_->crop.classic) delta = QTransform().rotate(-crop_.angle).map(delta);
    offset_ += delta;
    update();
    emit viewChanged();
}

// Page haut et Page bas : un écran de défilement, de côté avec Ctrl, dix points avec Maj. Origine et Fin : le coin haut
// gauche ou bas droit de l'image dans celui de la vue. Le zoom ne change pas (PhotoCraft #8057)
bool CanvasWidget::pageKey(const QKeyEvent* e)
{
    const Qt::KeyboardModifiers mods = e->modifiers() & ~Qt::KeypadModifier;
    const int key = e->key();
    const bool page = key == Qt::Key_PageUp || key == Qt::Key_PageDown;
    if ((!page && key != Qt::Key_Home && key != Qt::Key_End) || drag_ != Drag::None || text_ || (mods & ~(Qt::ShiftModifier | Qt::ControlModifier)) || (!page && mods))
        return false;
    const QSizeF size(width() - (vbar_ && vbar_->isVisible() ? vbar_->width() : 0), height() - (hbar_ && hbar_->isVisible() ? hbar_->height() : 0));
    if (page) {
        const bool sideways = mods & Qt::ControlModifier;
        const double step = (key == Qt::Key_PageUp ? 1 : -1) * ((mods & Qt::ShiftModifier) ? 10 : sideways ? size.width() : size.height());
        panBy(sideways ? QPointF(step, 0) : QPointF(0, step));
        return true;
    }
    // Dans une vue tournée ou en miroir, le coin de la vue d'où l'image s'étend
    const bool end = key == Qt::Key_End;
    const img::Document& doc = session_->doc();
    const QPointF corner = end ? QPointF(doc.width(), doc.height()) : QPointF(0, 0), inward = end ? QPointF(-1, -1) : QPointF(1, 1);
    const QPointF at = viewRotation().map(fromDoc(corner)), dir = viewRotation().map(fromDoc(corner + inward)) - at;
    panBy(QPointF(dir.x() >= 0 ? 0 : size.width(), dir.y() >= 0 ? 0 : size.height()) - at);
    return true;
}

void CanvasWidget::endFlick()
{
    flickTimer_.stop();
    flick_.stop();
}

// Un pas de l'élan, en pixels entiers de l'écran ; ce qui reste attend le pas suivant. Une vue changée entre-temps (zoom,
// centrage, limite de défilement) ou un autre onglet l'arrête (PhotoCraft #32944, #32983)
void CanvasWidget::flickStep()
{
    const auto step = flick_.advance(flickNow());
    if (!step || !isVisible() || drag_ != Drag::None || offset_ != flickOffset_ || zoom_ != flickZoom_) return endFlick();
    const double ratio = devicePixelRatioF();
    const QPointF wanted = flickRest_ + *step * ratio, whole(std::round(wanted.x()), std::round(wanted.y()));
    flickRest_ = wanted - whole;
    if (!whole.isNull()) {
        const QPointF before = offset_;
        panBy(whole / ratio);
        flickOffset_ = offset_;
        if (offset_ == before) return endFlick();
    }
    if (!flick_.gliding()) endFlick();
}

void CanvasWidget::zoomToolAt(double zoom, QPointF anchor)
{
    const double before = zoom_;
    zoomTo(zoom, anchor);
    if (zoom_ != before && !(zoomAll_ && zoomGesture_ == ZoomGesture::Scrub)) emit zoomToolUsed();
}

void CanvasWidget::zoomPressAt(QPointF pos, Qt::KeyboardModifiers mods, bool out)
{
    drag_ = Drag::Zoom;
    zoomGesture_ = ZoomGesture::Click;
    zoomOutGesture_ = out;
    // Ctrl ou Alt avec la Main, et non un Zoom tenu par ses propres touches : Maj entraîne les autres vues
    const bool hand = tools_->tool == Tool::Hand && !spaceDown_;
    zoomAll_ = !spaceDown_ && (tools_->zoomAllWindows || (hand && (mods & Qt::ShiftModifier)));
    // Zoom dynamique ; avec l'outil Zoom, Maj le remplace par le rectangle de zoom, comme dans Photoshop
    zoomScrubbing_ = (tools_->zoomScrubby || (spaceDown_ && out)) && (hand || !(mods & Qt::ShiftModifier));
    zoomPress_ = pos;
    zoomStartDoc_ = zoomEndDoc_ = toDoc(pos);
    zoomClock_.start();
    if (tools_->animatedZoom) zoomHoldTimer_.start();
    updateCursorShape();
}

void CanvasWidget::zoomMove(QPointF pos)
{
    const double screenX = viewRotation().map(pos).x();
    if (zoomGesture_ == ZoomGesture::Click || zoomGesture_ == ZoomGesture::Hold) {
        // Un clic tremblé reste un clic ; le zoom dynamique attend 12 points et compte à partir de là (PhotoCraft #18681)
        if (QLineF(pos, zoomPress_).length() < (zoomScrubbing_ ? 12 : 4)) return;
        if (zoomScrubbing_) {
            zoomGesture_ = ZoomGesture::Scrub;
            zoomScrubX_ = screenX;
            zoomScrubBase_ = zoom_;
            if (zoomAll_) emit zoomScrubbed(1, true);
        } else if (zoomGesture_ == ZoomGesture::Click) {
            zoomGesture_ = ZoomGesture::Marquee;
        } else {
            return; // zoom continu sans zoom dynamique : le bouton reste maintenu
        }
        zoomHoldTimer_.stop();
    }
    if (zoomGesture_ == ZoomGesture::Scrub) {
        // Vers la droite : zoom avant ; vers la gauche : zoom arrière ; autour du point appuyé
        zoomToolAt(zoomScrubBase_ * std::pow(2.0, (screenX - zoomScrubX_) / 150.0), zoomPress_);
        if (zoomAll_) emit zoomScrubbed(zoom_ / zoomScrubBase_, false);
    } else if (!zoomOutGesture_) { // un glisser en zoom arrière n'a pas de rectangle (PhotoCraft #28536)
        zoomEndDoc_ = toDoc(pos);
        update();
    }
}

void CanvasWidget::zoomRelease()
{
    zoomHoldTimer_.stop();
    drag_ = Drag::None;
    const bool activating = std::exchange(activatingPress_, false);
    // Zoom arrière sans zoom dynamique : un palier au relâchement, où que le glisser finisse
    if (zoomGesture_ == ZoomGesture::Marquee && zoomOutGesture_) zoomGesture_ = ZoomGesture::Click;
    else if (zoomGesture_ == ZoomGesture::Click && activating) return updateCursorShape();
    switch (zoomGesture_) {
    case ZoomGesture::Click: {
        // Un palier ; avec « Zoomer sur le point cliqué », le point cliqué vient au centre de la vue
        const QPointF docPoint = toDoc(zoomPress_);
        const double before = zoom_;
        // Déjà au plus petit zoom, un clic en zoom arrière remonte d'un palier ; le suivant y revient (PhotoCraft #17923)
        gliding([&] {
            zoomToShown(nextZoomStop(shownZoom(), !zoomOutGesture_ || shownZoom() <= minZoom() * 1.001), zoomPress_);
            if (tools_->zoomClickedToCenter) centerOn(docPoint);
        });
        if (zoomAll_) {
            if (zoom_ != before) emit zoomScaled(zoom_ / before);
        } else if (zoom_ != before || tools_->zoomClickedToCenter) {
            emit zoomToolUsed();
        }
        break;
    }
    case ZoomGesture::Marquee: {
        // La zone tracée remplit la vue
        const QRectF r = QRectF(zoomStartDoc_, zoomEndDoc_).normalized();
        if (r.width() > 0 && r.height() > 0) {
            const bool fill = zoomAll_ || (mods_ & Qt::ShiftModifier); // la vue est remplie, sans marge
            zoomToRect(r, fill);
            if (zoomAll_) emit zoomFramed(r, fill);
            else emit zoomToolUsed();
        }
        update();
        break;
    }
    case ZoomGesture::Scrub:
    case ZoomGesture::Hold: break;
    }
    updateCursorShape();
}

void CanvasWidget::gliding(const std::function<void()>& step)
{
    const auto [zoom, offset] = glideNow(); // un palier pendant le précédent part de l'image montrée
    const double before = zoom_;
    step();
    glide_.reset();
    if (!tools_->animatedZoom || !isVisible() || zoom_ == before) return endGlide();
    glide_ = Glide{zoom, zoom_, offset, offset_, {}};
    glide_->clock.start();
    glideTimer_.start();
}

// Le palier part lentement et accélère ; le point de l'image resté sur place l'est pendant tout le trajet
std::pair<double, QPointF> CanvasWidget::glideNow() const
{
    if (!glide_ || glide_->to != zoom_ || glide_->toOffset != offset_) return {zoom_, offset_};
    const double t = std::min(1.0, static_cast<double>(glide_->clock.elapsed()) / kGlideMs);
    if (t >= 1) return {zoom_, offset_};
    const double zoom = glide_->from * std::pow(glide_->to / glide_->from, t * t);
    const double part = glide_->to == glide_->from ? t * t : (zoom - glide_->from) / (glide_->to - glide_->from);
    return {zoom, glide_->fromOffset + (glide_->toOffset - glide_->fromOffset) * part};
}

double CanvasWidget::paintedZoom() const { return glideNow().first; }

void CanvasWidget::endGlide()
{
    glideTimer_.stop();
    if (std::exchange(glide_, {})) update();
}

CanvasWidget::Painted::Painted(CanvasWidget& view) : view_(view), zoom_(view.zoom_), offset_(view.offset_), exact_(view.exactOffset_)
{
    std::tie(view.zoom_, view.offset_) = view.glideNow();
    if (!exact_) view.exactOffset_ = view.offset_;
    if (view.glide_) return;
    // Le coin de l'image se peint sur un pixel entier de l'écran : à mi-chemin, des lignes se répètent et d'autres manquent.
    // Le décalage gardé reste exact ; en vue tournée d'un quart de tour ou en miroir, c'est le coin montré qui compte
    const QTransform turn = view.viewRotation();
    const bool quarter = std::abs(turn.m11()) < 1e-9 && std::abs(turn.m22()) < 1e-9;
    if (turn.type() <= QTransform::TxScale || quarter) view.offset_ = turn.inverted().map(view.onScreenPixel(turn.map(view.offset_)));
}

CanvasWidget::Painted::~Painted()
{
    view_.zoom_ = zoom_;
    view_.offset_ = offset_;
    view_.exactOffset_ = exact_;
}

void CanvasWidget::zoomBy(double factor)
{
    zoomTo(zoom_ * factor, hover_ ? lastPos_ : QPointF(viewRect().center()));
}

void CanvasWidget::zoomActual()
{
    zoomToShown(1, viewRect().center());
}

void CanvasWidget::openAtActualSize()
{
    openActual_ = true;
    if (!fitPending_) zoomActual();
}

QSize CanvasWidget::chromeSize() const
{
    // Marge d'« Ajuster à l'écran » de PhotoCraft (fit_margin_px) : 11 pixels d'écran de chaque côté, 10 en mode Bitmap
    const int margin = qCeil((session_->doc().color.format.mode == img::ColorMode::Bitmap ? 20 : 22) / devicePixelRatioF());
    const int around = margin + style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, this) + (extras_.rulers ? 16 : 0);
    return {around, around};
}

QSize CanvasWidget::displayedDocumentSize() const
{
    const auto& doc = session_->doc();
    const QSizeF extent = viewRotation().mapRect(QRectF(0, 0, doc.width(), doc.height())).size() * zoom_;
    return {qCeil(extent.width()), qCeil(extent.height())};
}

void CanvasWidget::fitToWindow(bool enlarge)
{
    fitRectToWindow(session_->doc().bounds(), enlarge, 0); // à l'ouverture, ne pas dépasser 100 % ; la commande agrandit (PhotoCraft #27039)
}

// Ce qu'Ajuster à l'écran montre : le document, avec la boîte de transformation ouverte ou celle de l'outil Déplacement, un pixel
// autour (PhotoCraft #27773)
std::optional<QRectF> CanvasWidget::shownTransformBox() const
{
    QPolygonF quad;
    if (const TransformState& t = tools_->transform; isTransforming()) {
        if (t.warp || t.puppet || t.perspective) return std::nullopt;
        for (const QPointF& c : {t.box.topLeft(), t.box.topRight(), t.box.bottomRight(), t.box.bottomLeft()}) quad << t.map(c);
        if (t.quad) quad = QPolygonF({(*t.quad)[0], (*t.quad)[1], (*t.quad)[2], (*t.quad)[3]});
    } else if (tools_->tool == Tool::Move && tools_->move.transformControls) {
        const auto box = moveControlsBox();
        if (!box) return std::nullopt;
        for (const QPointF& c : *box) quad << toDoc(c);
    } else return std::nullopt;
    return quad.boundingRect();
}

QRect CanvasWidget::fittedArea() const
{
    QRect area(0, 0, session_->doc().width(), session_->doc().height());
    if (const auto box = shownTransformBox()) area = area.united(box->adjusted(-1, -1, 1, 1).toAlignedRect());
    return area;
}

void CanvasWidget::fitOnScreen()
{
    const QRect a = fittedArea();
    // 18 pixels d'écran autour : les poignées dépassent à demi
    fitRectToWindow({a.x(), a.y(), a.width(), a.height()}, true, shownTransformBox() ? 18 / devicePixelRatioF() : 0);
}

void CanvasWidget::fitLayersToWindow()
{
    const img::Document& doc = session_->doc();
    img::Rect box, boards;
    // Rien que des plans de travail : leurs cadres ; mêlés à des calques, ceux-ci seuls comptent (PhotoCraft)
    bool onlyBoards = !doc.selectedLayers().empty();
    for (int i : doc.selectedLayers()) {
        if (doc.layer(i).artboard) boards = boards.united(doc.layer(i).artboard->rect);
        else onlyBoards = false;
    }
    if (onlyBoards && !boards.empty()) return fitRectToWindow(boards, true, 20);
    for (int i : doc.selectedLayers())
        if (doc.layer(i).hasPixels()) box = box.united(img::contentBounds(doc.layer(i)));
    // Rien à montrer, ou un seul calque qui dépasse en partie du document : comme Taille écran (PhotoCraft)
    const img::Rect page = doc.bounds(), seen = box.intersected(page);
    if (box.empty() || (doc.selectedLayers().size() == 1 && !seen.empty() && seen != box && seen != page)) return fitOnScreen();
    fitRectToWindow(box, true, 20);
}

void CanvasWidget::fitArtboardToWindow()
{
    // Affichage › Ajuster le plan de travail à l'écran : le plan du calque actif
    const img::Document& doc = session_->doc();
    const int b = img::artboardOf(doc, doc.active());
    if (b < 0) return;
    fitRectToWindow(doc.layer(b).artboard->rect, true, 30);
}

void CanvasWidget::fitRectToWindow(const img::Rect& box, bool enlarge, double margin)
{
    if (box.empty()) return;
    followSize();
    std::tie(zoom_, offset_) = fittedView(box, enlarge, margin);
    update();
    emit zoomChanged(zoom_);
    emit viewChanged();
}

std::pair<double, QPointF> CanvasWidget::fittedView(const img::Rect& box, bool enlarge, double margin) const
{
    // Dans la partie que les barres et les règles laissent (PhotoCraft #17924). Sans marge donnée, celle du document : 11 pixels
    // d'écran, 10 en Bitmap
    if (margin <= 0) margin = (session_->doc().color.format.mode == img::ColorMode::Bitmap ? 10 : 11) / devicePixelRatioF();
    const QRectF open = openArea();
    const QSizeF extent = viewRotation().mapRect(QRectF(0, 0, box.w, box.h)).size();
    const double fit = std::min((open.width() - 2 * margin) / extent.width(), (open.height() - 2 * margin) / extent.height());
    const double zoom = boundedZoom(enlarge ? fit : std::min(fit, screenzoom::scale(1, *this)));
    const QPointF center(box.x + box.w / 2., box.y + box.h / 2.);
    QPointF offset = unrotate(open.center()) - center * zoom;
    if (!viewTransformed()) offset = onScreenPixel(offset); // netteté des pixels à 100 %
    return {zoom, offset};
}

// Outil Main, sa touche tenue : appuyer montre l'image au zoom d'« Ajuster à l'écran » ; le relâchement rend l'ancien
// zoom, centré sur le cadre. Le zoom annoncé ne change pas. Au zoom ajusté même, la main déplace la vue (PhotoCraft #18847)
bool CanvasWidget::beginBirdsEye(QPointF pos)
{
    followSize();
    const auto [zoom, offset] = fittedView(session_->doc().bounds(), true, 0);
    if (std::abs(zoom_ - zoom) <= zoom * std::numeric_limits<float>::epsilon()) return false;
    const QPointF middle = QRectF(viewRect()).center(), seen = toDoc(middle);
    BirdsEye eye{zoom_, pos, {}, {}};
    zoom_ = zoom;
    offset_ = offset;
    update();
    emit viewChanged(); // les barres de défilement recentrent l'image entière : le cadre se place après
    eye.origin = fromDoc(seen);
    // Le pointeur garde sa place dans le cadre ; sous le zoom ajusté, il n'y a pas de cadre
    if (eye.zoom > zoom) eye.origin += (pos - middle) * (1 - zoom / eye.zoom);
    eye.center = eye.origin;
    birdsEye_ = eye;
    return true;
}

void CanvasWidget::endBirdsEye(bool restore)
{
    if (!birdsEye_) return;
    const BirdsEye eye = *birdsEye_;
    birdsEye_.reset();
    if (restore) {
        const QPointF center = toDoc(eye.center);
        zoom_ = eye.zoom;
        offset_ = QRectF(viewRect()).center() - center * zoom_;
        if (!viewTransformed()) offset_ = onScreenPixel(offset_);
    } else {
        drag_ = Drag::None;
        updateCursorShape();
        emit zoomChanged(zoom_);
    }
    update();
    emit viewChanged();
}

void CanvasWidget::wheelEvent(QWheelEvent* e)
{
    if (birdsEye_) return e->accept();
    // Comme dans Photoshop : la molette fait défiler verticalement, avec Ctrl horizontalement, et zoome
    // avec Alt (ou sans Alt, avec la préférence « Zoom avec la molette de défilement »). Avec Alt, Qt range le
    // mouvement dans l'axe horizontal : on prend l'axe qui a bougé.
    const QPoint d = e->angleDelta();
    const int steps = d.y() != 0 ? d.y() : d.x();
    if (steps == 0) return;
    const bool zooms = bool(e->modifiers() & Qt::AltModifier) != tools_->wheelZooms;
    const bool shift = e->modifiers() & Qt::ShiftModifier, ctrl = e->modifiers() & Qt::ControlModifier;
    if (shift && (zooms || ctrl)) {
        // Cran par cran : Maj passe au palier de zoom suivant ; Ctrl + Maj fait défiler d'une page de côté, sauf 16 points
        // (PhotoCraft #3695, #16778)
        if (steps > 0 != wheelRest_ > 0) wheelRest_ = 0;
        wheelRest_ += steps;
        const int notches = wheelRest_ / 120;
        wheelRest_ -= notches * 120;
        if (zooms) {
            for (int i = 0; i < std::abs(notches); ++i) zoomStep(notches > 0, wheelAnchor(unrotate(e->position())));
        } else if (notches) {
            panBy(QPointF(notches * (width() - 16.0), 0));
        }
    } else if (zooms) {
        zoomTo(zoom_ * std::pow(1.1, steps / 120.0), wheelAnchor(unrotate(e->position()))); // 10 % par cran (PhotoCraft #293)
    } else if (shift && d.x() == 0 && e->pixelDelta().isNull()) {
        panBy(QPointF(0, steps / 120.0 * (height() - 16.0))); // Maj et la molette d'une souris : une page par cran (PhotoCraft #12029)
    } else {
        // Défilement selon les axes de l'écran, même quand l'affichage est tourné
        const QPointF screen = (e->modifiers() & Qt::ControlModifier) ? QPointF(steps, 0) : QPointF(d.x(), d.y());
        panBy(screen);
    }
    e->accept();
}

// ---------------------------------------------------------------- saisie

namespace {
QString art16Reason()
{
    return CanvasWidget::tr("elle ne fonctionne pas avec les images 16 bits par couche (convertissez l'image en 8 bits par couche)");
}

// Dans ces cas précis, la profondeur prend la priorité sur le refus du calque (PhotoCraft #18505).
bool art16BeforeLayer(const img::Document& doc, const img::Layer& layer)
{
    if (doc.color.format.mode != img::ColorMode::Rgb || doc.color.format.sample != img::SampleType::U16 ||
        doc.layerCount() < 2 || layer.depth != 0) return false;
    if (layer.group) return layer.visible && doc.childrenOf(doc.active()).empty();
    if (!layer.hasPixels() || layer.text || layer.smart || layer.shape) return false;
    if (!layer.visible) return !(layer.allLocks() & (img::LockAll | img::LockPixels | img::LockTransparency));
    return layer.allLocks() & img::LockAll;
}
} // namespace

// La cible est le contenu d'un calque de texte ou d'un objet dynamique, à pixelliser avant d'être modifié
bool CanvasWidget::awaitsPixels() const
{
    const img::Layer* layer = session_->grayTarget() ? nullptr : session_->doc().activeLayer();
    return layer && (layer->text || layer->smart);
}

// Un outil qui peint, pressé sur un texte, une forme, un objet dynamique ou un remplissage. Vrai : l'appui s'arrête là. Le
// dialogue consomme le relâchement, et le prochain appui commencera le trait (PhotoCraft, rasterize_prompt::intercept)
bool CanvasWidget::asksPixels(const img::Layer& layer, bool eraserTip)
{
    if (tools_->tool == Tool::Remove && !eraserTip) {
        if (layer.text) return true;   // l'outil Retirer ne fait rien sur un texte (PhotoCraft #12553)
        if (layer.smart) return false; // et remplit un nouveau calque au-dessus d'un objet dynamique (#12555)
    }
    if (tools_->tool == Tool::Gradient && layer.text) { // le Dégradé classique refuse, sans proposer de pixelliser (#12016)
        emit refused(tr("Impossible d'utiliser l'outil Dégradé, car les pixels d'un calque de texte ne peuvent pas être modifiés sans pixelliser le calque."));
        return true;
    }
    if (tools_->tool == Tool::Gradient && layer.smart) {
        emit refused(tr("Impossible d'utiliser l'outil Dégradé, car l'objet dynamique n'est pas directement modifiable."), true);
        return true;
    }
    emit brushRasterizationRequested();
    return true;
}

// Pièce et Déplacement basé sur le contenu, lâchés sur un tel calque : la question de la pixellisation, sauf si le dépôt
// serait refusé ensuite, ce qui coûterait son contenu au calque pour rien (PhotoCraft #33348). Vrai : il a ses pixels
bool CanvasWidget::pixelsForDrop(QPoint offset)
{
    const bool moves = tools_->tool == Tool::ContentAwareMove;
    if (moves && !tools_->patch.transformOnDrop)
        if (const QString why = session_->contentMoveProblem(offset, tools_->patch); !why.isEmpty()) {
            emit message(why);
            return false;
        }
    if (refusedEmptyArea(offset)) return false;
    emit brushRasterizationRequested();
    return !awaitsPixels();
}

// Une sélection posée sur du vide : une alerte (PhotoCraft #12120, #12181). La Pièce en Destination ne refuse que si la sélection
// et l'endroit du dépôt sont vides tous les deux (#24835) ; le Déplacement qui lit tous les calques ne refuse pas
bool CanvasWidget::refusedEmptyArea(QPoint offset)
{
    if (tools_->tool == Tool::ContentAwareMove && tools_->patch.moveAllLayers) return false;
    if (!session_->patchAreaEmpty(QPoint())) return false;
    if (tools_->tool != Tool::ContentAwareMove && tools_->patch.destination && !session_->patchAreaEmpty(offset)) return false;
    QString name = toolName(tools_->tool);
    name[0] = name[0].toLower();
    emit refused(tr("Impossible d'utiliser l'%1 : la zone sélectionnée est vide.").arg(name));
    return true;
}

void CanvasWidget::refuse(Tool tool, Refusal why)
{
    if (diagnostics::enabled()) diagnostics::record("tool.refused", session_, tools_, {{"reason", int(why)}});
    // Le calque n'a pas de verrou à lui : c'est son groupe qu'il faut déverrouiller (PhotoCraft #20890)
    const img::Layer* held = session_->doc().activeLayer();
    const bool byGroup = held && (held->groupLocks & img::LockAll) && !(held->locks & (img::LockAll | img::LockPixels));
    // Le Dégradé dynamique alerte sur le masque de fusion d'un calque de pixels masqué ou tout verrouillé (PhotoCraft #18637)
    const bool heldMask = tool == Tool::Gradient && !tools_->gradient.classic && held && session_->editingMask() && !session_->editingFilterMask() && !session_->inQuickMask() &&
                          held->hasPixels() && !held->text && !held->smart && !held->shape &&
                          (why == Refusal::Hidden || (why == Refusal::Locked && (held->allLocks() & img::LockAll)));
    const QString reason = why == Refusal::Hidden        ? (heldMask ? tr("le masque de fusion cible est masqué") : tr("le calque cible est masqué"))
                           : why == Refusal::Locked      ? (byGroup ? tr("le groupe du calque est verrouillé") : tr("le calque est verrouillé"))
                           : why == Refusal::SourceGroup ? tr("la source est un groupe")
                           : why == Refusal::TargetGroup ? tr("la cible est un groupe")
                           : why == Refusal::Content     ? tr("le contenu du calque n'est pas directement modifiable")
                           : why == Refusal::NoLayer     ? tr("aucun calque n'est sélectionné")
                           : why == Refusal::Several     ? tr("plusieurs calques sont sélectionnés")
                           : why == Refusal::Dynamic     ? tr("le masque choisi est calculé d'après l'image (convertissez-le en masque peint)")
                                                         : tr("les pixels d'un groupe ne peuvent pas être modifiés sans fusionner le groupe");
    QString name = toolName(tool);
    name[0] = name[0].toLower();
    const QString text = tr("Impossible d'utiliser l'%1, car %2.").arg(name, reason); // « l'outil Pinceau »
    // Le Dégradé dynamique, la Gomme non verrouillée et Retirer masqué gardent la barre d'état, comme dans PhotoCraft ; un
    // groupe affiché alerte la Gomme aussi (#13090), et le Crayon alerte comme le Pinceau (#32950)
    // Sans calque actif, PhotoCraft refuse le trait dans la barre d'état
    // La Gomme alerte sur les pixels d'un calque de pixels dont l'œil est éteint ou qui est lui-même tout verrouillé ; masqué ou
    // verrouillé par son groupe, il garde la barre d'état (#28506)
    const img::Layer* target = session_->grayTarget() ? nullptr : session_->doc().activeLayer();
    const bool raster = target && target->hasPixels() && !target->text && !target->smart && !target->shape;
    // Sur un masque : l'œil éteint du calque, pour le masque d'un groupe, le masque filtrant (#28516) et, avec « Effacer de
    // l'historique », celui d'un calque de pixels (#28522)
    const img::Layer* masked = session_->editingMask() ? session_->doc().activeLayer() : nullptr;
    const bool closedEye = why == Refusal::Hidden && masked && !masked->visible &&
                           (masked->group || session_->editingFilterMask() || (tools_->eraseToHistory && masked->hasPixels() && !masked->text && !masked->smart && !masked->shape));
    const bool erases = why == Refusal::Group || why == Refusal::Several || closedEye || (why == Refusal::Hidden && raster && !target->visible) ||
                        (why == Refusal::Locked && (!target || (raster && (target->locks & img::LockAll))));
    // Le Dégradé classique alerte sur les pixels verrouillés d'un calque de pixels (PhotoCraft #32954)
    const bool classic = tool == Tool::Gradient && tools_->gradient.classic && why == Refusal::Locked && raster;
    const bool status = why == Refusal::NoLayer || (tool == Tool::Gradient && !classic && !heldMask) || tool == Tool::OutlineFill ||
                        (tool == Tool::Eraser && !erases) || (tool == Tool::Remove && why != Refusal::Locked) ||
                        // Les pixels d'un groupe masqué, au Correcteur et au Tampon (PhotoCraft #12111, #12608)
                        (why == Refusal::Hidden && target && target->group && (tool == Tool::Healing || tool == Tool::CloneStamp)) ||
                        // Un masque ou une couche : l'alerte ne vaut que pour les pixels (PhotoCraft #12653, #12685)
                        (why == Refusal::Hidden && !target && (tool == Tool::Blur || tool == Tool::Dodge));
    if (status) emit message(text);
    else emit refused(text);
}

// Le motif du tampon vient d'une image en couleurs indexées de la même palette (PhotoCraft)
bool CanvasWidget::ownPalette() const
{
    const auto &mine = session_->doc().color.table, &its = tools_->stampPattern().table;
    return mine && its && mine->colors == its->colors;
}

// Remplacement de couleur, en RVB : une cible sans couleurs à remplacer alerte avant le mode, l'œil et les verrous. Le masque d'un
// texte, d'une forme, d'un remplissage ou d'un objet dynamique garde le refus commun (PhotoCraft #17782, #17783)
QString CanvasWidget::replacementRefusal(const img::Layer& layer) const
{
    if (tools_->tool != Tool::ColorReplacement || session_->doc().color.format.mode != img::ColorMode::Rgb) return {};
    QString name = toolName(tools_->tool);
    name[0] = name[0].toLower();
    const auto because = [&](const QString& reason) { return tr("Impossible d'utiliser l'%1, car %2.").arg(name, reason); };
    if (session_->alphaTarget() >= 0 || session_->inQuickMask()) return because(tr("il ne fonctionne pas avec les couches alpha"));
    if (layer.adjustment) return because(tr("la cible est un calque de réglage"));
    const bool mask = session_->grayTarget() && !session_->editingFilterMask();
    if (layer.group) return mask ? because(tr("la cible est un groupe")) : QString();
    if (!layer.hasPixels() || layer.text || layer.smart || layer.shape || layer.fill || session_->editingFilterMask()) return {};
    const int colors = std::popcount(static_cast<unsigned>(session_->colorTarget()));
    if (mask || colors == 1) return because(tr("il ne fonctionne que dans les modes à couleurs complètes"));
    return session_->allColorsTargeted() ? QString() : because(tr("les couches cibles ne couvrent pas l'image composite"));
}

// Refus de PhotoCraft selon le mode et la profondeur du document ; vide : l'outil travaille
QString CanvasWidget::formatRefusal(Tool tool, img::PixelFormat f)
{
    using enum img::ColorMode;
    const bool real = f.sample == img::SampleType::F32, indexed = f.mode == Indexed, bitmap = f.mode == Bitmap, gray = f.mode == Grayscale;
    const QString fromIndexed = tr("il ne fonctionne pas avec les images en couleurs indexées (convertissez l'image en couleurs RVB)");
    const QString fromBitmap = tr("il ne fonctionne pas avec les images en mode Bitmap (convertissez l'image en niveaux de gris)");
    const QString fromReal = tr("il ne fonctionne pas avec les images 32 bits par couche (convertissez l'image en 8 ou 16 bits par couche)");
    const QString fullColor = tr("il ne fonctionne que dans les modes à couleurs complètes");
    QString why;
    switch (tool) {
    case Tool::Gradient:
    case Tool::OutlineFill:
    case Tool::MagicEraser:
    case Tool::QuickSelection:
    case Tool::MixerBrush: why = indexed ? fromIndexed : bitmap ? fromBitmap : QString(); break;
    case Tool::Blur: case Tool::Sharpen: case Tool::Smudge: case Tool::Dodge: case Tool::Burn: case Tool::Sponge:
        why = indexed ? fromIndexed : bitmap ? fromBitmap : QString();
        break;
    case Tool::Healing: case Tool::SpotHealing: case Tool::Patch: case Tool::Remove: // (#32973)
    case Tool::ContentAwareMove: // (PhotoCraft #12181)
    case Tool::PatternStamp: why = indexed ? fromIndexed : QString(); break; // un motif ne garde pas de table des couleurs
    case Tool::SelectionBrush:
    case Tool::ArtHistoryBrush: why = bitmap ? fromBitmap : QString(); break; // le reste dépend de l'état source (pointerPress)
    case Tool::MagicWand: // (#27202)
    case Tool::PaintBucket: why = bitmap ? fromBitmap : QString(); break;
    case Tool::BackgroundEraser:
        why = indexed ? fromIndexed : bitmap ? fromBitmap : real && (gray || f.mode == Rgb || f.mode == Cmyk || f.mode == Lab) ? fromReal : QString();
        break;
    case Tool::ColorReplacement: why = indexed ? fromIndexed : bitmap || (gray && !real) ? fullColor : real && f.mode == Rgb ? fromReal : QString(); break;
    case Tool::RedEye: why = indexed || gray || f.mode == Cmyk ? fullColor : QString(); break;
    default: break;
    }
    return toolRefusal(tool, why);
}

QString CanvasWidget::toolRefusal(Tool tool, const QString& why)
{
    if (why.isEmpty()) return {};
    QString name = toolName(tool);
    name[0] = name[0].toLower();
    return tr("Impossible d'utiliser l'%1, car %2.").arg(name, why);
}

// Contour du tracé refuse aussi des outils que le geste admet (PhotoCraft #29339)
QString CanvasWidget::strokePathRefusal(Tool tool, img::PixelFormat f)
{
    if (const QString why = formatRefusal(tool, f); !why.isEmpty()) return why;
    const bool spot = tool == Tool::SpotHealing;
    if (f.mode == img::ColorMode::Bitmap && (spot || tool == Tool::Healing))
        return toolRefusal(tool, tr("il ne fonctionne pas avec les images en mode Bitmap (convertissez l'image en niveaux de gris)"));
    if (f.mode == img::ColorMode::Rgb && f.sample == img::SampleType::F32 && (spot || tool == Tool::Dodge || tool == Tool::Burn || tool == Tool::Sponge))
        return toolRefusal(tool, tr("il ne fonctionne pas avec les images 32 bits par couche (convertissez l'image en 8 ou 16 bits par couche)"));
    return {};
}

bool CanvasWidget::moveStandIn(Qt::KeyboardModifiers mods) const
{
    if (!(mods & Qt::ControlModifier) || isTransforming() || polygon_ || text_) return false;
    const Tool t = tools_->tool;
    if ((mods & Qt::AltModifier) && showsBrush()) return false; // Ctrl + Alt + glisser y règle la taille de la forme
    if (ToolState::pathTool(t) || ToolState::shapeTool(t)) return false;
    switch (t) {
    case Tool::Move: case Tool::Hand: case Tool::RotateView: case Tool::Crop: case Tool::Slice:
    case Tool::SliceSelect: return false;
    // Sans cadre, ni coin déjà posé, Ctrl seul y est le Déplacement ; un cadre garde la touche (PhotoCraft #18083)
    case Tool::PerspectiveCrop: return !(mods & Qt::AltModifier) && !pquad_ && pclicks_.empty() && drag_ == Drag::None;
    // Avec Alt aussi, ces outils gardent leur propre appui (PhotoCraft #13457)
    case Tool::Ruler: case Tool::Count: case Tool::Note: return !(mods & Qt::AltModifier);
    case Tool::ColorSampler: return samplerAt(lastPos_) < 0; // sur un point, la touche est pour lui
    default: return true;
    }
}

// Ctrl + flèches déplacent-elles comme l'outil Déplacement ? Avec les outils dont Ctrl est ce Déplacement, hors des gestes et
// de la saisie d'un texte (PhotoCraft, hold_keys::cmd_nudges)
bool CanvasWidget::ctrlNudges() const
{
    if (isTransforming() || polygon_ || draft_.isOpen() || text_ || drag_ != Drag::None) return false;
    const Tool t = tools_->tool;
    if (ToolState::pathTool(t) || ToolState::shapeTool(t)) return false;
    switch (t) {
    case Tool::Hand: case Tool::RotateView: case Tool::Crop: case Tool::PerspectiveCrop: case Tool::Slice: case Tool::SliceSelect: return false;
    default: return true;
    }
}

// Ce que montre Ctrl avec un outil qui cède l'appui au Déplacement : sa flèche, la copie avec Alt. Les rectangles et les
// lassos montrent en plus, sur la sélection, les ciseaux (ou la flèche simple si les pixels flottent déjà) ; ailleurs, en
// Précis ou sur un calque de texte, qui n'a pas de pixels à couper, ils gardent leur curseur (PhotoCraft, cursor_over)
std::optional<QCursor> CanvasWidget::standInCursor(bool precise, Qt::KeyboardModifiers held) const
{
    const qreal ratio = devicePixelRatioF();
    const bool alt = held & Qt::AltModifier;
    const QCursor mover = alt ? paintcursors::arrowWithMark(Mark::Copy, ratio) : paintcursors::arrowWithIcon(QLatin1String(toolInfo(Tool::Move).icon), ratio);
    const Tool t = tools_->tool;
    if ((!tools_->marquee() && t != Tool::Lasso && t != Tool::PolygonLasso && t != Tool::MagneticLasso) || !hover_) return mover;
    const img::Document& doc = session_->doc();
    const img::Layer* l = doc.activeLayer();
    const bool text = l && l->text && session_->alphaTarget() < 0;
    const QPointF d = toDoc(lastPos_);
    const int x = static_cast<int>(std::floor(d.x())), y = static_cast<int>(std::floor(d.y()));
    if (!doc.hasSelection() || !doc.bounds().contains(x, y) || doc.selection().at(x, y) == 0) return precise || text ? std::nullopt : std::optional(mover);
    if (alt) return mover;
    if (session_->hasFloatingPixels()) return QCursor(Qt::ArrowCursor);
    return text ? mover : paintcursors::arrowWithMark(Mark::Scissors, ratio);
}

// L'appui de l'outil Déplacement
bool CanvasWidget::moveTakesPixels() const
{
    // Plusieurs calques, un texte, une forme, un objet dynamique, un groupe, ou un réglage dont la vignette est ciblée se déplacent
    // en entier (PhotoCraft #27066, moves_selected_pixels_with)
    const img::Layer* l = session_->doc().activeLayer();
    if (!l || (l->allLocks() & (img::LockPosition | img::LockAll))) return false;
    if (session_->hasFloatingPixels()) return true;
    if (!session_->doc().hasSelection()) return false;
    if (session_->alphaTarget() >= 0 || session_->doc().movesInks(session_->doc().activeOrNone())) return true;
    if (session_->doc().selectedLayers().size() > 1) return false;
    return session_->maskChosen() || (l->hasPixels() && !l->text && !l->shape && !l->smart && !l->group);
}

// Un plan masqué, verrouillé ou l'un de plusieurs plans sélectionnés n'a pas d'étiquette à presser : l'outil Déplacement
// garde ces appuis (PhotoCraft #25451)
int CanvasWidget::moveLabelBoard(QPointF pos) const
{
    const int board = artboardLabelAt(pos);
    if (board < 0) return -1;
    const img::Document& doc = session_->doc();
    const img::Layer& l = doc.layer(board);
    if (!l.visible || (l.allLocks() & (img::LockAll | img::LockPosition | img::LockAutoNest))) return -1;
    if (doc.isSelected(board)) {
        int boards = 0;
        for (const int i : doc.selectedLayers()) boards += doc.layer(i).artboard ? 1 : 0;
        if (boards > 1) return -1;
    }
    return board;
}

// L'étiquette d'un plan sous le pointeur, quand un appui de l'outil Déplacement la prendrait : même au-dessus d'une zone vide
// d'un autre plan, elle montre la flèche et la croix de l'outil, ou la copie avec Alt (PhotoCraft, move_label_cursor)
bool CanvasWidget::moveOverLabel() const
{
    return tools_->tool == Tool::Move && drag_ == Drag::None && hover_ && !text_ && !isTransforming() &&
           !(QGuiApplication::queryKeyboardModifiers() & (Qt::ShiftModifier | Qt::ControlModifier)) && !moveTakesPixels() && moveLabelBoard(lastPos_) >= 0;
}

// Outil Déplacement avec Ctrl, au-dessus de l'image : la pointe de flèche pleine, sans la croix. Relevé sans sélection sous
// le pointeur ni cadre des Options de transf. (PhotoCraft #25465)
bool CanvasWidget::moveShowsHead(Qt::KeyboardModifiers held) const
{
    return tools_->tool == Tool::Move && drag_ == Drag::None && hover_ && (held & Qt::ControlModifier) && !(tools_->move.transformControls && moveControlsRect()) &&
           QRectF(session_->docRect()).contains(toDoc(lastPos_));
}

// Outil Déplacement, Sélection automatique : la flèche simple sur une zone vide d'un plan de travail, où un appui ne
// déplace rien ; relevé sans touche et sans le cadre des Options de transf. (PhotoCraft #25451), avec une sélection aussi (#27053)
bool CanvasWidget::moveShowsArrow() const
{
    // Dans la sélection aussi, quelles que soient les touches sauf Alt (PhotoCraft, inside_selection)
    if (tools_->tool == Tool::Move && drag_ == Drag::None && hover_ && !(QGuiApplication::queryKeyboardModifiers() & Qt::AltModifier) && session_->doc().hasSelection()) {
        const QPointF d = toDoc(lastPos_);
        const int x = static_cast<int>(std::floor(d.x())), y = static_cast<int>(std::floor(d.y()));
        if (session_->docRect().contains(x, y) && session_->doc().selection().at(x, y) > 0) return true;
    }
    // En mode Masque sans sélection à l'entrée ni depuis, tant qu'aucune couche alpha n'est ciblée (PhotoCraft #19629)
    if (tools_->tool == Tool::Move && (drag_ == Drag::None || drag_ == Drag::LayerMarquee) && !(QGuiApplication::queryKeyboardModifiers() & Qt::AltModifier) && !session_->doc().hasSelection()) {
        const auto& channels = session_->doc().channels;
        const int target = session_->alphaTarget();
        const bool alpha = target >= 0 && !channels[static_cast<size_t>(target)].quickMask;
        if (!alpha && std::any_of(channels.begin(), channels.end(), [](const img::AlphaChannel& c) { return c.quickMask && c.fromNothing; })) return true;
    }
    return tools_->tool == Tool::Move && drag_ == Drag::None && hover_ && tools_->move.autoSelect && QGuiApplication::queryKeyboardModifiers() == Qt::NoModifier &&
           !(tools_->move.transformControls && moveControlsRect()) && !moveOverLabel() && moveOverEmptyBoard(lastPos_);
}

bool CanvasWidget::moveOverEmptyBoard(QPointF pos) const
{
    const img::Document& doc = session_->doc();
    const QPointF d = toDoc(pos);
    const int board = img::artboardAt(doc, d.x(), d.y());
    if (board < 0 || !doc.shown(board)) return false;
    return session_->layerAt(QPoint(static_cast<int>(std::floor(d.x())), static_cast<int>(std::floor(d.y()))), false) < 0;
}

// Repart des calques choisis à l'appui : un cadre qui rétrécit en rend
void CanvasWidget::pickMarqueeLayers()
{
    const img::Document& doc = session_->doc();
    if (doc.selectedLayers() != layerMarqueeFrom_ || doc.activeOrNone() != layerMarqueeActive_) {
        if (layerMarqueeActive_ >= 0) session_->setLayerSelection(layerMarqueeFrom_, layerMarqueeActive_);
        else session_->deselectLayers();
    }
    const QRectF frame = layerMarqueeRect();
    if (frame.isEmpty()) return;
    if (!session_->selectLayersIn(frame, tools_->move.autoGroup, layerMarqueeAdd_,
                                  layerMarqueeStandIn_ ? Session::LayerPick::Unlocked : Session::LayerPick::Movable) &&
        layerMarqueeClears_ && !layerMarqueeAdd_)
        session_->deselectLayers();
}

// Relâché, ou Échap : les calques touchés en dernier restent choisis ; seule la sélection finale est une étape d'action
void CanvasWidget::endLayerMarquee()
{
    drag_ = Drag::None;
    // Un clic sans glisser sur le plan de travail, hors de l'image, désélectionne les calques (PhotoCraft) ; avec la sélection
    // automatique, un clic entre les plans de travail aussi (PhotoCraft #25460)
    if (const QPointF p = layerMarqueePress_; !layerMarqueeLeft_ && !layerMarqueeAdd_ &&
                                      (layerMarqueeClears_ || p.x() < 0 || p.y() < 0 || p.x() >= session_->doc().width() || p.y() >= session_->doc().height()))
        session_->deselectLayers();
    recorder::selection(session_->doc(), recorder::Picked{layerMarqueeFrom_, layerMarqueeActive_});
    updateCursorShape();
    update();
    emit layerMarqueeChanged();
}

std::optional<QSizeF> CanvasWidget::layerMarqueeSize() const
{
    if (drag_ != Drag::LayerMarquee) return std::nullopt;
    return layerMarqueeRect().size();
}

// Ce que le cadre prend : commencé à 100 ou 200 %, un pixel de plus de chaque côté (PhotoCraft #28544)
QRectF CanvasWidget::layerMarqueeRect() const
{
    const QRectF r = QRectF(pressDoc_, currentDoc_).normalized();
    return !r.isEmpty() && (layerMarqueeZoom_ == 1 || layerMarqueeZoom_ == 2) ? r.adjusted(-1, -1, 1, 1) : r;
}

std::optional<CanvasWidget::LayerDrag> CanvasWidget::layerDrag() const
{
    if (isTransforming()) return std::nullopt;
    if (loneBackground_ && (drag_ == Drag::BackgroundMove || drag_ == Drag::LayerMarquee)) {
        const img::Document& doc = session_->doc();
        if (doc.layerCount() != 1 || !doc.layer(0).background || doc.layer(0).uid != loneBackground_) return std::nullopt; // il a changé depuis l'appui
        return LayerDrag{drag_ == Drag::LayerMarquee ? layerMarqueePress_ : pressDoc_, false, loneBackground_, drag_ == Drag::BackgroundMove && !backgroundAlert_};
    }
    if (drag_ == Drag::MoveLayer && lockedDrag_ == LockedDrag::None && !moveBefore_.empty()) return LayerDrag{pressDoc_};
    if (drag_ == Drag::MoveSelected && !session_->grayTarget()) return LayerDrag{pressDoc_, session_->liftedLayer().has_value()};
    return std::nullopt;
}

void CanvasWidget::abandonLayerDrag()
{
    if (drag_ == Drag::MoveLayer) {
        if (moveCarries_ && !moved_.isNull()) session_->moveOutlineTo(moveOutline_, 0, 0, true);
        if (!moved_.isNull() || moveDuplicated_) session_->takeBackLayers(moveBefore_, moveActive_);
    } else if (drag_ == Drag::MoveSelected) {
        session_->moveSelectedTo(0, 0);
    } else if (drag_ != Drag::BackgroundMove && drag_ != Drag::LayerMarquee) return;
    moved_ = {};
    duplicatePending_ = false;
    if (drag_ == Drag::BackgroundMove || drag_ == Drag::LayerMarquee) {
        const bool marquee = std::exchange(drag_, Drag::None) == Drag::LayerMarquee;
        if (marquee) emit layerMarqueeChanged();
        // Le rectangle de la sélection automatique l'a désélectionné : il redevient le calque choisi, comme un calque qu'elle prend
        if (loneBackground_ && session_->doc().selectedLayers() != std::vector<int>{0}) session_->setActiveLayer(0);
    }
    penDown_ = false;
    pointerRelease();
    updateCursorShape();
    update();
}

bool CanvasWidget::dragLeaves(QPointF global, bool released, Qt::KeyboardModifiers mods) { return layerDragOut && layerDrag() && layerDragOut(global.toPoint(), released, mods); }

void CanvasWidget::movePress(QPointF pos, Qt::KeyboardModifiers mods, bool standIn)
{
    // L'arrière-plan, seul calque de son document : tiré sur un autre, il y est copié, quoi que fasse l'appui ici. Sans la
    // sélection automatique, il doit être choisi, comme un calque que l'outil déplace (PhotoCraft #27054)
    loneBackground_ = 0;
    backgroundAlert_ = false;
    lockedDrag_ = LockedDrag::None;
    if (const img::Document& own = session_->doc(); !standIn && !(mods & (Qt::ControlModifier | Qt::AltModifier)) && own.layerCount() == 1 && own.layer(0).background &&
                                                    (tools_->move.autoSelect || own.selectedLayers() == std::vector<int>{0}) && !own.hasSelection() && !session_->inQuickMask() &&
                                                    !session_->grayTarget() && !own.movesInks(0) && session_->layerModeRefusal().isEmpty() &&
                                                    own.color.format.mode != img::ColorMode::Duotone) {
        const QPointF d = toDoc(pos);
        if (session_->docRect().contains(QPoint(static_cast<int>(std::floor(d.x())), static_cast<int>(std::floor(d.y()))))) loneBackground_ = own.layer(0).uid;
    }
    // Un appui sur l'étiquette du nom d'un plan de travail sélectionne le plan et l'outil Plan de travail, qui prend la
    // suite du geste : un clic sélectionne, un glisser déplace le plan avec son contenu, Alt le copie (PhotoCraft
    // #25451). Maj et Ctrl gardent leur sens dans l'outil Déplacement ; les pixels sélectionnés se déplacent de partout
    if (!standIn && !(mods & (Qt::ShiftModifier | Qt::ControlModifier)) && !moveTakesPixels()) {
        if (const int board = moveLabelBoard(pos); board >= 0) {
            const img::Document& doc = session_->doc();
            if (doc.selectedLayers() != std::vector<int>{board}) {
                const auto before = recorder::picked(doc);
                session_->setActiveLayer(board);
                recorder::selection(doc, before);
            }
            emit artboardToolRequested();
            boardMove_ = board;
            boardMoved_ = {};
            boardCopy_ = boardLocked_ = false;
            moveBounds_ = doc.layer(board).artboard->rect;
            pressDoc_ = toDoc(pos);
            drag_ = Drag::BoardMove;
            emit toolOptionsChanged();
            return;
        }
    }
    // Options de transf. : une poignée du cadre lance la transformation manuelle, qui prend le geste
    // au premier mouvement (PhotoCraft #25468)
    if (!standIn && tools_->move.transformControls && moveControlAt(pos) >= 0) {
        moveControl_ = moveControlAt(pos);
        drag_ = Drag::MoveControl;
        return;
    }
    const img::Document& doc = session_->doc();
    const QPointF d = toDoc(pos);
    const QPoint at(static_cast<int>(std::floor(d.x())), static_cast<int>(std::floor(d.y())));
    const bool shift = mods & Qt::ShiftModifier;
    // Dans la sélection, l'appui garde le calque actif et tire ses pixels sélectionnés. En dehors, c'est un appui ordinaire : il
    // choisit un calque comme sans sélection, et le glisser déplace les calques entiers et la sélection avec eux. Sans calque
    // actif, un appui dans la sélection choisit aussi, et prend les pixels sélectionnés du calque choisi (PhotoCraft #27053)
    const bool inSelection = session_->insideSelection(at), inside = inSelection && doc.hasActive(), outside = !inSelection && doc.hasSelection();
    bool takesPixels = inside && moveTakesPixels();
    if (!takesPixels) session_->dropFloating(); // un appui qui ne la tire pas pose la pièce qui flotte
    movePicked_ = false;
    const auto marquee = [&](bool clears = false) {
        layerMarqueeAdd_ = shift;
        layerMarqueeStandIn_ = standIn;
        layerMarqueeClears_ = clears;
        layerMarqueeFrom_ = session_->doc().selectedLayers();
        layerMarqueeActive_ = session_->doc().activeOrNone();
        layerMarqueePress_ = pressDoc_;
        layerMarqueeZoom_ = zoom_;
        layerMarqueeLeft_ = false;
        drag_ = Drag::LayerMarquee;
        update();
        emit layerMarqueeChanged();
    };
    // Sélection automatique : le calque sous le pointeur devient actif. Ctrl l'inverse le temps du clic dans l'outil
    // Déplacement ; quand c'est Ctrl qui donne l'outil, l'option est prise telle quelle (PhotoCraft)
    // Le seul calque est l'arrière-plan, sans sélection : un glisser simple dans l'image propose sa conversion, même avec la
    // sélection automatique (PhotoCraft #24802)
    const bool converts = !standIn && mods == Qt::NoModifier && doc.layerCount() == 1 && doc.hasActive() && doc.layer(0).background && !doc.movesInks(0) && session_->moveLocked(0) &&
                          !doc.hasSelection() && session_->docRect().contains(at);
    if (!inside && !converts && !(!standIn && onMoveControlsLine(pos)) && tools_->move.autoSelect != (!standIn && bool(mods & Qt::ControlModifier))) {
        int hit = session_->layerAt(at, tools_->move.autoGroup, standIn ? Session::LayerPick::Unlocked : Session::LayerPick::Movable);
        if (const int shown = standIn || tools_->move.autoGroup || mods != Qt::NoModifier ? -1 : cycledLayer(at); shown >= 0) hit = shown; // montré par [ ou ]
        // Rien à prendre : un rectangle qui choisira des calques
        if (hit < 0 && (!standIn || session_->layerAt(at, false) < 0)) {
            // Sur un calque que la sélection automatique ne prend pas (verrouillé) : les calques sont d'abord
            // désélectionnés, sauf avec Maj (PhotoCraft)
            const bool locked = !standIn && session_->layerAt(at, false) >= 0;
            if (locked && !shift) {
                const auto before = recorder::picked(doc);
                session_->deselectLayers();
                recorder::selection(doc, before);
            }
            // Parti d'à côté des plans de travail, un cadre qui ne touche aucun calque les désélectionne (PhotoCraft #28547)
            const bool beside = !standIn && img::artboardAt(doc, d.x(), d.y()) < 0 &&
                                std::ranges::any_of(doc.layers(), [](const img::Layer& l) { return l.artboard.has_value(); });
            return marquee(locked || beside);
        }
        if (hit >= 0) {
            const bool locked = standIn && session_->moveLocked(hit);
            const auto before = recorder::picked(doc);
            const int activeBefore = doc.activeOrNone();
            // Maj : le calque touché rejoint la sélection de calques, ou la quitte, actif ou non ; seul, il reste (PhotoCraft #11102)
            if (shift) {
                if (!standIn || !doc.isSelected(hit)) session_->toggleLayerSelected(hit);
            } else if (hit != doc.activeOrNone() && !doc.isSelected(hit)) session_->setActiveLayer(hit, tools_->move.expandGroup);
            const bool refused = refuseHiddenPick && refuseHiddenPick();
            recorder::selection(doc, before);
            movePicked_ = doc.activeOrNone() != activeBefore;
            if (refused) return; // le geste ne déplace aucun calque non listé (PhotoCraft #27780)
            if (locked) return marquee();
        }
    }
    if (movePicked_ && inSelection) takesPixels = moveTakesPixels();
    const img::Layer* layer = doc.activeLayer();
    if (!layer) return;
    // L'arrière-plan ne se déplace pas, mais ses pixels sélectionnés oui (Photoshop) ; beginMoveSelected() juge
    // Alt copie les calques, ce que refusent les documents en Couleurs indexées, Bitmap et Multicouche : le glisser ne
    // doit pas déplacer l'original à la place (PhotoCraft #27888)
    const bool copyRefused = (mods & Qt::AltModifier) && !doc.selectedLayers().empty() && !session_->duplicateRefusal().isEmpty();
    if ((session_->moveLocked(doc.active()) || copyRefused) && !takesPixels) {
        if (layer->background && !doc.movesInks(doc.active()) && !standIn && mods == Qt::NoModifier && doc.selectedLayers().size() == 1 && doc.shown(doc.active()) && session_->docRect().contains(at)) {
            drag_ = Drag::BackgroundMove; // tiré : la fenêtre propose de le convertir en calque normal
            backgroundAlert_ = doc.layerCount() > 1; // parmi d'autres calques : dit seulement qu'il est verrouillé (PhotoCraft #19855)
            return;
        }
        if (loneBackground_ && !copyRefused) { // dit au relâchement, s'il n'est pas allé dans un autre document
            backgroundAlert_ = true;
            drag_ = Drag::BackgroundMove;
            return;
        }
        // Un seul calque verrouillé par lui-même, à 100 %, sans masque ni effets : le glisser montre où il irait, et le message vient
        // au relâchement (PhotoCraft #19855). Autrement il vient au premier mouvement ; un clic ne dit rien
        const bool shows = !copyRefused && !standIn && !layer->background && actualSize() && !doc.hasSelection() && doc.selectedLayers().size() == 1 && doc.shown(doc.active()) &&
                           (layer->locks & (img::LockPosition | img::LockAll)) && !layer->mask && !layer->vmask && !layer->style;
        lockedDrag_ = shows ? LockedDrag::Shown : LockedDrag::Refused;
        lockedWhy_ = tr("Impossible de déplacer le calque : sa position est verrouillée.");
    } else if (const QString why = takesPixels ? QString() : session_->moveRefusal(); !why.isEmpty()) {
        lockedDrag_ = LockedDrag::Refused;
        lockedWhy_ = why;
    }
    if (lockedDrag_ == LockedDrag::Refused) {
        moved_ = {};
        drag_ = Drag::MoveLayer;
        return;
    }
    // Plusieurs calques choisis se déplacent même si le calque actif est masqué (PhotoCraft #18136)
    if ((takesPixels || doc.selectedLayers().size() < 2) && !doc.shown(doc.active())) {
        emit message(tr("Le calque actif est masqué : impossible de le déplacer."));
        return;
    }
    moved_ = {};
    moveCopies_ = mods & Qt::AltModifier;
    moveDuplicated_ = false;
    // Une pièce qui flotte peut être sortie tout entière du document : il n'y a alors plus de sélection
    if (takesPixels && (session_->doc().hasSelection() || (!moveCopies_ && session_->hasFloatingPixels()))) {
        // Avec une sélection : ses pixels se déplacent (Alt : dupliqués), comme dans Photoshop. Ceux qui flottent encore
        // continuent, sans être recoupés
        moveResumes_ = !moveCopies_ && session_->resumeMoveSelected();
        if (moveResumes_) moveCopies_ = session_->floatingCopy();
        const QString error = moveResumes_ ? QString() : session_->beginMoveSelected(mods & Qt::AltModifier, session_->docColor(toRgba8(tools_->background)));
        if (!error.isEmpty()) {
            if (error == Session::emptyMoveWhy()) emit refused(error);
            else emit message(error);
            return;
        }
        snapSkipLayer_ = session_->doc().active(); // le calque change pendant le geste : pas d'aimant sur lui
        moveBounds_ = session_->doc().selection().bounds(); // le magnétisme suit les pixels déplacés
        if (moveBounds_.empty()) moveBounds_ = session_->movedPixels();
        drag_ = Drag::MoveSelected;
        return;
    }
    // Un groupe, un texte, une forme, un objet dynamique et plusieurs calques vont aussi entiers, d'où que parte le glisser
    const auto whole = [&](int i) { return doc.layer(i).group || doc.layer(i).text || doc.layer(i).shape || doc.layer(i).smart; };
    const std::vector<int> chosen = doc.selectedLayers();
    moveCarries_ = doc.hasSelection() && (outside || chosen.size() > 1 || std::ranges::any_of(chosen, whole));
    moveOutline_ = moveCarries_ ? doc.selection() : img::Mask();
    duplicatePending_ = (mods & Qt::AltModifier) && lockedDrag_ == LockedDrag::None;
    moveBefore_ = session_->doc().layers();
    moveActive_ = session_->doc().activeOrNone();
    snapSkipLayer_ = session_->doc().active();
    moveBounds_ = movedBounds(false);
    moveShown_ = movedBounds(true);
    movedBoards_.clear();
    for (const int b : session_->movedBlocks())
        if (const auto& board = session_->doc().layer(b).artboard) movedBoards_.emplace_back(board->rect.x, board->rect.y, board->rect.w, board->rect.h);
    captureStartFrames();
    moveType_.reset();
    if (const std::vector<int> blocks = session_->movedBlocks(); blocks.size() == 1)
        if (const TypeGuides* type = typeGuidesOf(session_->doc().layer(blocks.front()))) moveType_ = *type;
    drag_ = Drag::MoveLayer;
    return;
}

// Le Compteur vise le centre du pixel, même sur la table de montage (PhotoCraft #11761).
static QPointF countPixel(QPointF p)
{
    return {std::floor(p.x()) + 0.5, std::floor(p.y()) + 0.5};
}

// Un appui pendant une transformation : une poignée, le point de référence, la grille ou la boîte, quel que soit l'outil
void CanvasWidget::transformPress(QPointF pos, Qt::KeyboardModifiers mods)
{
    const QPointF docPos = toDoc(pos);
    pressDoc_ = currentDoc_ = docPos;
    pressMods_ = mods_ = mods;
    TransformState& t = tools_->transform;
    if (t.warp && t.pendingSplit) { // fractionnement armé : il se place au clic, puis se désarme
        if (auto w = img::splitWarp(*t.warp, img::P2{docPos.x(), docPos.y()}, *t.pendingSplit)) t.warp = std::move(w);
        t.pendingSplit.reset();
        updateCursorShape();
        update();
        emit transformChanged();
        return;
    }
    transformDragged_ = false;
    transformGrab_ = {};
    if (t.typeStyle()) { // rien à saisir sur un texte
        drag_ = Drag::None;
        return;
    }
    transformPart_ = transformPartAt(pos, mods);
    // Un clic sans touche à plus de 200 pixels d'écran de la boîte valide la transformation d'un calque, où qu'il tombe ; plus
    // près, il tourne. Ailleurs, c'est ce que touche le clic qui décide, au relâchement (PhotoCraft #25012, #28323)
    if (transformPart_ == TransformRotate && !t.warp && !t.contentAware && transformMode_ == TransformMode::Free && mods == Qt::NoModifier &&
        !nearTransform(pos) && (transformDistanceDecides() || clickAppliesTransform(docPos))) {
        applyTransform();
        return;
    }
    // Un côté ou un coin se déplace de la course du pointeur, il ne saute pas à lui (PhotoCraft #28326)
    if (transformPart_ < 8 && !t.warp && !t.contentAware && transformMode_ == TransformMode::Free) {
        transformGrab_ = t.map(boxHandle(t.box, transformPart_)) - pressDoc_;
        pressDoc_ += transformGrab_;
    }
    transformStart_ = t;
    if (transformPart_ == TransformPivot) {
        // Saisi sur lui-même, ou posé sous le pointeur par Alt + clic (PhotoCraft)
        pivotGrab_ = pivotShownAt(pos) ? docPos - t.pivot() : QPointF();
        if (pivotGrab_.isNull()) {
            t.setPivot(docPos);
            update();
            emit transformChanged();
        }
    }
    if (t.warp) {
        warpClick_ = img::P2{docPos.x(), docPos.y()};
        if (transformPart_ >= WarpPoint && t.warp->mesh) warpClick_ = t.warp->mesh->points[static_cast<size_t>(transformPart_ - WarpPoint)];
    }
    if (t.warp && t.warp->mesh && transformPart_ == TransformMove) warpGrab_ = t.warp->toMesh().paramAt({docPos.x(), docPos.y()});
    // Ancres choisies (PhotoCraft) : Maj + clic sur une ancre l'ajoute ou la retire, Maj + glisser ailleurs trace
    // un rectangle qui en ajoute ; un glisser sur une ancre hors du choix la choisit seule ; un clic ailleurs vide
    warpToggle_ = false;
    warpMarquee_.reset();
    if (t.warp && t.warp->style == img::WarpStyle::Custom && t.warp->mesh) {
        const bool shift = mods & Qt::ShiftModifier;
        const size_t nx = t.warp->mesh->nx();
        if (transformPart_ >= WarpPoint) {
            const size_t k = static_cast<size_t>(transformPart_ - WarpPoint);
            const bool anchor = k % nx % 3 == 0 && k / nx % 3 == 0;
            std::vector<size_t> sel = warpSelection();
            if (shift && anchor) warpToggle_ = true;
            else if (std::find(sel.begin(), sel.end(), k) == sel.end()) setWarpSelection(anchor ? std::vector<size_t>{k} : std::vector<size_t>{});
        } else if (shift) {
            transformPart_ = WarpMarquee;
            warpMarquee_ = QRectF(pos, pos);
        } else {
            setWarpSelection({});
        }
    }
    drag_ = Drag::Transform;
}

void CanvasWidget::pointerPress(QPointF pos, double pressure, Qt::MouseButton button, Qt::KeyboardModifiers mods, bool eraserTip)
{
    diagnostics::input("pointer.press", session_, tools_, button, mods, eraserTip, zoom_, pen_);
    holdBrushPreview();
    session_->endNudges();
    endFlick();
    if (drag_ != Drag::None) return;
    emit canvasPressed();
    lastPos_ = pos;
    if (tools_->tool == Tool::Zoom || tools_->tool == Tool::Hand) zoomPressHint_ = infoHint();
    const auto finder = qScopeGuard([this] {
        syncObjectFinder();
        // Le geste commencé a son propre curseur : pointe de flèche de Déplacement, signe gardé d'une sélection
        if (pathLent_ || drag_ == Drag::MoveLayer || drag_ == Drag::MoveSelected || drag_ == Drag::BackgroundMove || drag_ == Drag::Lasso || drag_ == Drag::Marquee ||
            (polygon_ && drag_ == Drag::None))
            updateCursorShape();
    });
    // Début d'un trait éventuel : le lissage part de ce point
    smoother_.reset();
    mirrorSmoother_.reset();
    mirrorAxis_.reset();
    smoothTimer_.stop();
    strokeClock_.start();
    strokeShownNs_ = strokeFrameNs_ = 0;
    stampOffset_.reset();
    {
        const QPointF d = toDoc(pos);
        smoothStart_ = {d.x(), d.y(), static_cast<float>(pressure), 0.0, pose_.pen, pose_};
        strokeLast_ = d;
    }
    moveNs_ = 0;
    lineStroke_ = false;
    strokeAxis_.reset();
    // L'espace tenu depuis la fenêtre d'un autre document vaut pour celui de l'appui (PhotoCraft #27038)
    if (auto* other = qobject_cast<CanvasWidget*>(QApplication::focusWidget()); button == Qt::LeftButton && other && other != this && other->spaceDown_) holdSpace(this);
    if (button == Qt::LeftButton && (spaceDown_ || tools_->tool == Tool::Hand) && (mods & (Qt::ControlModifier | Qt::AltModifier))) {
        zoomPressAt(pos, mods, bool(mods & Qt::AltModifier)); // Ctrl + Espace, Alt + Espace, ou Ctrl et Alt avec la Main : outil Zoom momentané
        return;
    }
    if (button == Qt::MiddleButton || (button == Qt::LeftButton && (spaceDown_ || tools_->tool == Tool::Hand))) {
        drag_ = Drag::Pan;
        flick_.press(flickNow());
        if (button == Qt::LeftButton && !spaceDown_ && !pen_ && tools_->handKeyHeld) beginBirdsEye(pos);
        updateCursorShape();
        return;
    }
    if (editBox_) { // la boîte d'une fenêtre ouverte prend les appuis
        if (button != Qt::LeftButton) return;
        const QPointF d = toDoc(pos);
        editPart_ = editBoxPart(*editBox_, d, kEditBoxReach / zoom_);
        if (editPart_ == 0) return;
        editStart_ = d;
        editFrom_ = *editBox_;
        drag_ = Drag::EditBox;
        return;
    }
    if (gesturePress(pos, button, mods)) return;
    if (button != Qt::LeftButton) return;
    // Déformation de la marionnette : le clic est pour les épingles, quel que soit l'outil
    if (isPuppetWarping()) {
        if (puppetPress(pos, mods)) drag_ = Drag::Puppet;
        return;
    }
    if (isPerspectiveWarping()) { // Déformation de perspective : le clic est pour les plans
        if (perspectivePress(pos, mods)) drag_ = Drag::PerspectiveWarp;
        return;
    }
    if (camBox_) { // Transformer en cas de dépôt : la boîte prend les appuis (canvascontentmove.cpp)
        contentMovePress(pos, mods);
        return;
    }

    if (!text_ && guidePress(pos, mods)) return;
    if (bucketsPasteboard(pos, mods)) {
        emit pasteboardColorPicked(tools_->foreground);
        return;
    }
    // Avec la Pipette, Ctrl sur une cible déplace ce point, comme l'indique l'aide (#11749).
    const bool carrySampler = tools_->tool == Tool::Eyedropper && mods == Qt::ControlModifier && samplerAt(pos) >= 0;
    if (!carrySampler && moveStandIn(mods)) {
        pressDoc_ = currentDoc_ = toDoc(pos);
        pressMods_ = mods_ = mods & ~Qt::ControlModifier;
        movePress(pos, mods & ~Qt::ControlModifier, true);
        return;
    }
    if (isTransforming() && tools_->tool != Tool::Zoom && tools_->tool != Tool::RotateView) {
        transformPress(pos, mods);
        return;
    }
    if (ToolState::typeTool(tools_->tool) && textPress(pos, mods)) return;
    if (slicePress(pos, mods)) return;
    if (tools_->tool == Tool::ObjectSelection) {
        objStart_ = objEnd_ = toDoc(pos);
        objPoints_ = {objStart_};
        objOp_ = opFor(mods);
        drag_ = Drag::ObjectSelect;
        return;
    }
    const bool paintSampler = altPicks(tools_->tool, mods) && (mods & Qt::ShiftModifier);
    if (carrySampler || paintSampler || tools_->tool == Tool::ColorSampler || (tools_->tool == Tool::Eyedropper && (mods & Qt::ShiftModifier))) {
        // Maj avec la Pipette, Maj + Alt avec la pipette temporaire des outils de peinture.
        // Échantillonnage de couleur : un clic pose un point (dix au plus) ; sur un point, on le déplace, et avec
        // Alt on le supprime
        std::vector<QPoint> points = session_->samplers();
        const int hit = samplerAt(pos);
        if (hit >= 0 && (mods & Qt::AltModifier)) {
            points.erase(points.begin() + hit);
            session_->setSamplers(std::move(points));
            update();
            return;
        }
        const QPointF d = toDoc(pos);
        const QPoint px(static_cast<int>(std::floor(d.x())), static_cast<int>(std::floor(d.y())));
        if (hit >= 0) {
            samplerDrag_ = hit;
        } else {
            // L'Échantillonnage part aussi de la table de montage : le relâchement décide (PhotoCraft #11729)
            if (tools_->tool != Tool::ColorSampler && !session_->docRect().contains(px)) return;
            if (static_cast<int>(points.size()) >= Session::kMaxSamplers) {
                // Une alerte, et non un mot dans la barre d'état (PhotoCraft #11743)
                auto* box = new QMessageBox(QMessageBox::Warning, QStringLiteral("Imagine"),
                                            tr("Vous ne pouvez pas utiliser plus de %1 échantillons de couleur.").arg(Session::kMaxSamplers), QMessageBox::Ok, this);
                box->setObjectName(QStringLiteral("samplerLimit"));
                box->setAttribute(Qt::WA_DeleteOnClose);
                box->open();
                return;
            }
            points.push_back(px);
            samplerDrag_ = static_cast<int>(points.size()) - 1;
            tools_->hideColorSamplers = false; // un nouveau point sans marque ni ligne semblerait sans effet
            session_->setSamplers(std::move(points), paintSampler); // sinon l'étape vient au relâchement, à la place finale
        }
        if (paintSampler) { // La pipette temporaire pose le point sans l’entraîner avec le pinceau.
            samplerDrag_ = -1;
            if (hit < 0) emit samplerPlaced();
            update();
            return;
        }
        samplerPress_ = d;
        samplerNew_ = hit < 0;
        pressMods_ = mods;
        samplerAnchor_ = session_->samplers()[static_cast<size_t>(samplerDrag_)];
        drag_ = Drag::Sampler;
        update();
        return;
    }
    if (tools_->tool == Tool::RotateView) {
        // Rotation de l'affichage : on tourne autour du centre de la vue en glissant
        drag_ = Drag::Rotate;
        rotateStartAngle_ = viewAngle_;
        rotateStart_ = viewRotation().map(pos);
        return;
    }
    if (tools_->tool == Tool::Zoom) {
        // Zoom avant ; avec Alt, ou en mode zoom arrière : zoom arrière (le geste se décide au glisser ou au relâcher)
        zoomPressAt(pos, mods, tools_->zoomOut != bool(mods & Qt::AltModifier));
        return;
    }
    if (tools_->tool == Tool::Gradient && livePress(pos, mods)) {
        if (gradientGesture()) emit gradientGestureChanged();
        return;
    }
    pickFill_ = shapeAltPicks(pos, mods);
    if (tools_->tool == Tool::Eyedropper || altPicks(tools_->tool, mods) || pickFill_) {
        pickBefore_ = {tools_->foreground, tools_->background};
        picked_ = {};
        drag_ = Drag::Pick;
        pickBackground_ = tools_->tool == Tool::Eyedropper && (mods & Qt::AltModifier); // jugé à l'appui, pour tout le geste (PhotoCraft #32940)
        pickStart(pos);
        if (eyedropperHeld()) emit hoverChanged(toDoc(pos)); // les couleurs du panneau Infos se vident dès l'appui
        return;
    }
    const QPointF docPos = toDoc(pos);
    pressDoc_ = currentDoc_ = (tools_->marquee() || ToolState::shapeTool(tools_->tool) || tools_->tool == Tool::Crop) ? snapPoint(docPos) : docPos;
    pressMods_ = mods_ = mods;
    // Tampon de duplication : Alt + clic pose le point source (et oublie le décalage aligné)
    if ((tools_->tool == Tool::CloneStamp || tools_->tool == Tool::Healing) && (mods & Qt::AltModifier)) {
        const CloneSample sample = tools_->tool == Tool::Healing ? tools_->heal.sample : tools_->clone.sample;
        const img::Layer* layer = session_->doc().activeLayer();
        if ((sample == CloneSample::Current && !session_->grayTarget() && (!layer || !layer->hasPixels())) ||
            (sample == CloneSample::CurrentAndBelow && !layer)) {
            diagnostics::record("clone.source.refused", session_, tools_);
            emit message(cloneSourceHint());
            return;
        }
        // Dans la source active du panneau Source de duplication, qui garde sa transformation
        CloneSlot& slot = tools_->clone.slot();
        slot.source = docPos;
        slot.owner = session_;
        slot.document = session_->title();
        slot.layer = layer ? QString::fromStdString(layer->name) : QString();
        slot.offset.reset();
        tools_->heal.offset.reset();
        diagnostics::record("clone.source.set", session_, tools_);
        emit message(tr("Point source défini."));
        emit cloneSourceChanged();
        return;
    }

    if (tools_->tool == Tool::Move) {
        movePress(pos, mods, false);
        return;
    }

    // Outils de sélection en mode « Nouvelle sélection », sans touche : glisser à l'intérieur de la sélection
    // déplace son contour (Photoshop)
    if (overOutline(docPos, mods)) {
        outlineStart_ = session_->doc().selection();
        moveBounds_ = outlineStart_.bounds();
        moved_ = {};
        outlineDragged_ = false;
        currentDoc_ = snapPoint(docPos);
        drag_ = Drag::MoveOutline;
        updateCursorShape();
        return;
    }

    if (tools_->tool == Tool::Ruler) {
        // Une extrémité se déplace, le sommet du rapporteur et la ligne emportent toute la règle (PhotoCraft #11981) ; Alt sur
        // une extrémité ouvre le rapporteur ; ailleurs, une nouvelle ligne
        rulerBefore_ = ruler_;
        pressDoc_ = docPos;
        const auto part = rulerPartAt(pos);
        rulerPart_ = part.value_or(RulerPart::End);
        if (!part) {
            ruler_ = Ruler{docPos, docPos, {}};
        } else if ((mods & Qt::AltModifier) && (part == RulerPart::Start || part == RulerPart::End)) {
            if (part == RulerPart::End) std::swap(ruler_->start, ruler_->end);
            ruler_->protractor = ruler_->start;
            rulerPart_ = RulerPart::Protractor;
        }
        drag_ = Drag::Ruler;
        update();
        emit rulerChanged();
        return;
    }
    if (tools_->tool == Tool::OutlineFill) {
        if (!canStartOutline()) {
            if (polygon_) cancelPolygon();
            return;
        }
        if (draft_.isOpen()) return draftPress(pos, mods);
        outlineGesture_ = tools_->outlineFill.shape;
        if (*outlineGesture_ != OutlineFillSettings::Shape::Freehand) {
            pressDoc_ = currentDoc_ = snapPoint(docPos);
            drag_ = Drag::Marquee;
            return;
        }
    }
    if (tools_->marquee()) {
        dragOp_ = opFor(mods);
        // Sans sélection, les touches de l'appui n'ont pas d'opération à choisir : elles agissent sur la forme (PhotoCraft #16790)
        if (!session_->doc().hasSelection()) pressMods_ = {};
        // Rangée et colonne d'un pixel : elles suivent le pointeur et se posent au relâchement (marqueeRect())
        drag_ = Drag::Marquee;
        update(); // une rangée, une colonne et une taille fixe se voient dès l'appui
        return;
    }
    if (!freeform_.empty() && tools_->tool == Tool::FreeformPen) {
        const img::PathPoint point{docPos.x(), docPos.y()};
        if (freeform_.back() != point) {
            freeformStraights_.push_back(freeform_.size());
            freeform_.push_back(point);
            emit penDraftChanged();
        }
        drag_ = Drag::Freeform;
        update();
        return;
    }
    if (tools_->usingMagneticPen() && (magnetic_ || !(mods & Qt::ControlModifier))) {
        magneticClick(pos, mods, pressure);
        return;
    }
    if (shapeBoxPress(pos, mods)) return;
    if (textPathPress(pos, mods)) return;
    if (ToolState::pathTool(tools_->tool) || lendsPathSelection(mods)) {
        pressDoc_ = currentDoc_ = docPos;
        pathPress(pos, docPos, mods);
        return;
    }
    if (tools_->tool == Tool::Artboard) {
        artboardPress(pos, mods);
        return;
    }
    if (tools_->tool == Tool::Frame) {
        framePress(pos, mods);
        return;
    }
    if (ToolState::shapeTool(tools_->tool)) {
        shapeStart_ = shapeEnd_ = snapPoint(docPos);
        shapeMods_ = mods;
        // Comme Photoshop : en mode Forme, avec un seul calque de forme choisi, Maj, Alt ou Maj + Alt tenus au début
        // du glisser ajoutent la forme à ce calque (Combiner, Soustraire, Intersection) ; ces touches gardent
        // ensuite leur rôle (proportions, depuis le centre)
        shapePressOp_.reset();
        {
            const img::Document& d = session_->doc();
            const img::Layer* l = d.activeLayer();
            int selected = 0;
            for (int i = 0; i < d.layerCount(); ++i) selected += d.isSelected(i) ? 1 : 0;
            const bool shift = mods & Qt::ShiftModifier, alt = mods & Qt::AltModifier;
            // Pas pour le Trait sur une forme inversée : l'inversion porterait aussi sur lui (PhotoCraft)
            const bool inverted = tools_->tool == Tool::Line && l && l->vmask && l->vmask->inverted;
            const bool rounded = tools_->tool == Tool::EllipseShape || tools_->tool == Tool::Line;
            // Maj seule, Ellipse et Trait : un calque masqué ou entièrement verrouillé ne prend rien (PhotoCraft #33970)
            const bool skips = rounded && shift && !alt && l && (!l->visible || (l->locks & img::LockAll));
            if (tools_->shape.mode == ToolState::ShapeMode::Path && (rounded || tools_->tool == Tool::CustomShape) && shift != alt && !(mods & Qt::ControlModifier))
                shapePressOp_ = shift ? img::PathOp::Combine : img::PathOp::Subtract; // en mode Tracé, ces outils seulement (PhotoCraft #33961, #33423)
            if (tools_->shape.mode == ToolState::ShapeMode::Shape && session_->alphaTarget() < 0 && l && l->shape && !inverted && !skips && selected == 1 && !(mods & Qt::ControlModifier) && (shift || alt))
                shapePressOp_ = shift && alt ? img::PathOp::Intersect : shift ? img::PathOp::Combine : img::PathOp::Subtract;
        }
        drag_ = Drag::Shape;
        return;
    }
    if (tools_->tool == Tool::PerspectiveCrop) {
        // Le premier geste, ou le premier coin, désélectionne d'abord, dans un état à lui (PhotoCraft #11975)
        if (!pquad_ && pclicks_.empty()) dropSelection();
        pquadPart_ = perspectivePartAt(pos);
        pquadPicked_ = pquadPart_ < 0 || pquadPart_ == PerspectiveTurn ? PerspectiveMove : pquadPart_;
        if (pquad_) pquadStart_ = *pquad_;
        drag_ = Drag::Perspective;
        return;
    }
    if (tools_->tool == Tool::Crop) {
        cropPart_ = cropTurns() && (tools_->crop.straighten || (mods & Qt::ControlModifier)) ? static_cast<int>(CropLine) : cropPartAt(pos);
        cropHiddenAt_ = {}; // un clic seul remontre le cadre
        update();
        cropStart_ = cropFrame();
        cropStartEdited_ = cropEdited_;
        cropStartShift_ = cropEdited_ && !tools_->crop.classic ? cropShift_ : QPointF();
        cropPressInverse_ = viewRotation().inverted();
        cropPress_ = cropTo_ = cropPart_ == CropLine ? snapPoint(docPos) : docPos;
        drag_ = Drag::Crop;
        return;
    }
    if (tools_->tool == Tool::Patch || tools_->tool == Tool::ContentAwareMove) {
        // Dans la sélection et sans touche : on glisse la pièce ; sinon, on trace une sélection au lasso
        const img::Document& doc = session_->doc();
        const int px = static_cast<int>(std::floor(docPos.x())), py = static_cast<int>(std::floor(docPos.y()));
        const bool inside = doc.hasSelection() && doc.bounds().contains(px, py) && doc.selection().at(px, py) > 0;
        if (inside && !(mods & (Qt::ShiftModifier | Qt::AltModifier))) {
            const img::Layer* layer = doc.activeLayer();
            if (!layer) return refuse(tools_->tool, Refusal::NoLayer);
            if (!session_->grayTarget() && !layer->hasPixels())
                return refuse(tools_->tool, layer->group ? Refusal::Group : Refusal::Content);
            if (session_->editingDynamicMask()) return emit brushRasterizationRequested();
            if (session_->targetLocked()) {
                refuse(tools_->tool, Refusal::Locked);
                return;
            }
            if (!doc.shown(doc.active())) {
                refuse(tools_->tool, Refusal::Hidden);
                return;
            }
            if (session_->refusedBeforeClip()) return;
            // Avec Échantillonner tous les calques, le contenu d'un texte ou d'un objet dynamique n'est pas à écrire
            if (tools_->tool == Tool::ContentAwareMove && tools_->patch.moveAllLayers && awaitsPixels()) return refuse(tools_->tool, Refusal::Content);
            patchOffset_ = {};
            if (tools_->tool == Tool::ContentAwareMove) {
                const bool merged = tools_->patch.moveAllLayers && !session_->grayTarget();
                contentMoveDrag_ = session_->copyImage(merged, &contentMoveOrigin_);
            }
            drag_ = Drag::Patch;
            return;
        }
        dragOp_ = opFor(mods);
        path_.assign(1, docPos);
        drag_ = Drag::Lasso;
        updateSelectionArea();
        return;
    }
    if (tools_->tool == Tool::Lasso || tools_->tool == Tool::OutlineFill) {
        draftPress(pos, mods);
        return;
    }
    if (tools_->tool == Tool::PolygonLasso || tools_->tool == Tool::MagneticLasso) {
        if (tools_->tool == Tool::MagneticLasso) magneticClick(pos, mods, pressure);
        else draftPress(pos, mods);
        return;
    }
    if (tools_->tool == Tool::SelectionBrush) {
        if (const auto why = formatRefusal(tools_->tool, session_->doc().color.format); !why.isEmpty()) {
            emit refused(why);
            return;
        }
        const auto& doc = session_->doc();
        const auto& b = tools_->selectionBrush.brush;
        const bool sub = selectionBrushSubtracts(*tools_, doc, mods);
        selectBrushStroke_ = std::make_unique<img::SelectionBrushStroke>(doc.selection(), doc.width(), doc.height(), b.size, b.hardness,
                                                                         b.opacity, sub);
        drag_ = Drag::SelectBrush;
        path_.clear();
        const bool connected = (mods & Qt::ShiftModifier) && selectBrushEnd_;
        if (connected) addSelectionDab(*selectBrushEnd_);
        addSelectionDab(docPos, connected);
        return;
    }
    if (tools_->tool == Tool::QuickSelection) {
        if (const auto why = formatRefusal(tools_->tool, session_->doc().color.format); !why.isEmpty()) {
            emit refused(why);
            return;
        }
        // Sans sélection, Alt et le mode Soustraire commencent une nouvelle sélection (#12925).
        quickOp_ = (mods & Qt::AltModifier) ? img::Mask::Op::Subtract : (mods & Qt::ShiftModifier) ? img::Mask::Op::Add : tools_->quick.op;
        if (quickOp_ == img::Mask::Op::Subtract && !session_->doc().hasSelection()) quickOp_ = img::Mask::Op::Replace;
        path_ = {docPos};
        drag_ = Drag::Quick;
        update();
        return;
    }
    if (tools_->tool == Tool::Note) {
        // Un clic sur une note la choisit (et le glisser la déplace) ; ailleurs, il pose une nouvelle note
        if (const int hit = noteAt(pos); hit >= 0) {
            session_->selectNote(hit);
            const img::PointF at = session_->doc().notes[static_cast<size_t>(hit)].position;
            noteGrab_ = docPos - QPointF(at.x, at.y);
            noteDrag_ = hit;
            drag_ = Drag::Note;
            return;
        }
        if (QRectF(session_->docRect()).contains(docPos)) {
            const QColor c = tools_->noteShown ? tools_->noteShown->color : tools_->noteColor;
            const QString author = tools_->noteShown ? tools_->noteShown->author : tools_->noteAuthor;
            session_->addNote(docPos, author, {static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue()), 255});
            emit noteCreated();
        }
        return;
    }
    if (tools_->tool == Tool::Count) {
        // Un clic pose un repère ; sur un repère : Alt + clic le supprime, un glisser le déplace
        const auto hit = countAt(pos);
        if (hit && (mods & Qt::AltModifier)) {
            session_->removeCount(hit->first, hit->second);
            updateCursorShape();
            return;
        }
        if (hit || !(mods & Qt::AltModifier)) { // le repère neuf se pose au relâchement, là où est le pointeur (PhotoCraft #33322)
            countDrag_ = hit.value_or(std::pair{-1, -1});
            drag_ = Drag::Count;
            lastPos_ = pos;
        }
        updateCursorShape();
        return;
    }
    if (tools_->tool == Tool::MagicWand) {
        // En Bitmap, tout clic est refusé, même hors de l'image ou dans la sélection, qui restent (PhotoCraft #27202)
        if (const auto why = formatRefusal(tools_->tool, session_->doc().color.format); !why.isEmpty()) {
            emit refused(why);
            return;
        }
        const WandSettings& w = tools_->wand;
        const QPoint at(static_cast<int>(std::floor(docPos.x())), static_cast<int>(std::floor(docPos.y())));
        img::Mask::Op op = opFor(mods);
        // Hors de l'image, un clic simple désélectionne ; sans sélection, retirer ou croiser en fait une nouvelle (PhotoCraft)
        if (!session_->docRect().contains(at)) {
            if (op != img::Mask::Op::Replace) return;
            // Chaque clic compte pour une étape, même sans sélection (PhotoCraft #12572)
            if (session_->doc().hasSelection()) dropSelection();
            else session_->commit(tr("Désélectionner"));
            return;
        }
        const auto selected = [this] { return session_->doc().hasSelection() && !session_->doc().selection().empty(); };
        if ((op == img::Mask::Op::Subtract || op == img::Mask::Op::Intersect) && !selected()) op = img::Mask::Op::Replace;
        if (session_->magicWand(at, w.sampleSize, w.tolerance, w.contiguous, w.antialias, w.allLayers, op))
            recorder::add({.kind = recorder::Kind::Wand, .v = {double(at.x()), double(at.y()), recorder::Op::Pixels, double(w.tolerance), double(w.antialias),
                                                               double(recorder::Op::Recorded | int(op) | (w.contiguous ? 0 : recorder::Op::AnyPlace) | (w.allLayers ? recorder::Op::AllLayers : 0))}});
        if (!selected()) emit wandFoundNothing();
        return;
    }

    // Alt + clic du Correcteur localisé, qui n'a pas de source à définir : rien n'est corrigé (PhotoCraft #12563)
    if (tools_->tool == Tool::SpotHealing && !eraserTip && (mods & Qt::AltModifier) && !(mods & Qt::ControlModifier)) return spotSourceAlert();
    if (tools_->painting())
        strokeUndo_ = StrokeUndo{session_->strokeMark(), strokeEnd_, strokeStepsBack_, strokeBreaks_, autoEraseChain_,
                                 tools_->tool == Tool::MixerBrush ? std::optional(tools_->mixerState) : std::nullopt, tools_->clone.slot().offset, tools_->heal.offset};
    const auto unused = qScopeGuard([this] { if (drag_ != Drag::Paint) strokeUndo_.reset(); });
    if (tools_->tool == Tool::AdjustmentBrush) {
        // Pinceau de réglage : « Choisir un objet » prend un clic ou un rectangle ; sinon le trait peint le masque d'un
        // calque de réglage (le suivant du même réglage, ou un nouveau)
        if ((mods & Qt::AltModifier) && !(mods & Qt::ControlModifier)) {
            // Alt + clic : prélève la couleur de premier plan (le gris du masque s'il est ciblé), avec ou sans « Choisir un objet »,
            // qui reste tel quel (PhotoCraft #20043, #31615)
            const QPoint at(static_cast<int>(std::floor(docPos.x())), static_cast<int>(std::floor(docPos.y())));
            if (session_->editingMask() && !session_->editingFilterMask() && session_->docRect().contains(at)) {
                const int gray = session_->chosenMask()->value(at.x(), at.y());
                emit colorPicked(QColor(gray, gray, gray), false);
            } else if (!session_->editingMask()) {
                pickBackground_ = false;
                pick(pos);
            }
            return;
        }
        // Couleurs indexées : l'outil refuse. Un réglage devenu indisponible dans ce mode reste choisi et refuse aussi,
        // sans calque ni état d'historique (PhotoCraft #25443)
        if (session_->doc().color.format.mode == img::ColorMode::Indexed) {
            emit refused(tr("Impossible de terminer votre requête, car l'outil ne fonctionne pas avec les images en couleurs indexées. Convertissez "
                            "l'image en mode RVB ou dans un autre mode pris en charge avant de l'utiliser."));
            return;
        }
        if (followAdjustmentLayer(*tools_, session_->doc().activeLayer(), session_->doc().color.format)) emit toolOptionsChanged();
        if (const auto& entries = adjustmentBrushEntries(); tools_->adjustmentBrush.entry >= 0 && tools_->adjustmentBrush.entry < static_cast<int>(entries.size()) &&
                                                            adjustmentBrushUnavailable(entries[static_cast<size_t>(tools_->adjustmentBrush.entry)], session_->doc().color.format)) {
            emit refused(tr("Impossible de terminer votre requête, car le type de réglage sélectionné pour l'outil n'est pas disponible dans le mode d'image actuel."));
            return;
        }
        // Le calque de réglage dont le trait peindrait le masque est masqué (PhotoCraft #31672)
        if (const img::Document& d = session_->doc(); d.hasActive() && !d.shown(d.active())) {
            const auto& entries = adjustmentBrushEntries();
            const int used = adjustmentBrushEntryIn(tools_->adjustmentBrush.entry, d.color.format);
            if (used >= 0 && used < static_cast<int>(entries.size()) && adjustmentBrushPaints(entries[static_cast<size_t>(used)], d.activeLayer()) &&
                !session_->chosenMask()->dynamic) {
                refuse(tools_->tool, Refusal::Hidden);
                return;
            }
        }
        if (tools_->adjustmentBrush.chooseObject) {
            objStart_ = objEnd_ = toDoc(pos);
            drag_ = Drag::AdjustObject;
            return;
        }
        if (!adjustmentBrushPrepare()) return;
    }
    img::Layer* layer = session_->doc().activeLayer();
    // Sans calque actif, une couche alpha ciblée se peint quand même (PhotoCraft) : un calque vide tient lieu du calque
    // (pas de verrou, rien à garder)
    static img::Layer noLayer;
    if (!layer && session_->alphaTarget() >= 0 && (tools_->painting() || tools_->tool == Tool::PaintBucket || tools_->tool == Tool::Gradient)) {
        noLayer = img::Layer();
        layer = &noLayer;
    }
    if (!layer) { // Sélection › Désélectionner les calques : rien à peindre
        if (session_->doc().layerCount() > 0) refuse(tools_->tool, Refusal::NoLayer);
        return;
    }
    if (tools_->tool == Tool::ArtHistoryBrush && !eraserTip && !session_->grayTarget() && art16BeforeLayer(session_->doc(), *layer)) {
        emit refused(tr("Impossible d'utiliser %1, car %2.").arg(tr("la forme d'historique artistique"), art16Reason()));
        return;
    }
    if (const QString why = eraserTip ? QString() : replacementRefusal(*layer); !why.isEmpty()) {
        emit refused(why);
        return;
    }
    if (const QString why = inkRefusal(tools_->tool, mods, eraserTip); !why.isEmpty()) {
        emit refused(why);
        return;
    }
    // Plusieurs calques choisis ne donnent ni au Pinceau, ni à la Gomme, ni à la Gomme d'arrière-plan, ni au Tampon de duplication, ni au
    // Correcteur, ni à Densité − ou +, ni à la Goutte d'eau un calque à peindre ; une couche alpha, le mode Masque et un masque filtrant se peignent quand même (PhotoCraft #31937, #28517, #33250, #33251, #33264, #33526, #33407, #33978)
    const bool several = session_->alphaTarget() < 0 && !session_->editingFilterMask() && session_->doc().selectedLayers().size() > 1;
    if (several && (eraserTip || tools_->tool == Tool::Brush || tools_->tool == Tool::Eraser || tools_->tool == Tool::BackgroundEraser || tools_->tool == Tool::CloneStamp || tools_->tool == Tool::Healing || tools_->tool == Tool::Dodge || tools_->tool == Tool::Burn || tools_->tool == Tool::Blur)) {
        refuse(eraserTip ? Tool::Eraser : tools_->tool, Refusal::Several);
        return;
    }
    // Un groupe n'a pas de pixels à peindre
    const bool fills = tools_->tool == Tool::PaintBucket || tools_->tool == Tool::Gradient || tools_->tool == Tool::MagicEraser ||
                       tools_->tool == Tool::RedEye;
    // Une forme ou un calque de remplissage n'en a pas encore : la question de la pixellisation vient après les refus
    const bool filled = layer->fill && !layer->group && !layer->adjustment && !layer->filterLayer;
    if ((tools_->painting() || fills) && !layer->hasPixels() && !filled &&
        !session_->grayTarget()) { // une couche alpha ciblée se peint quel que soit le calque
        const bool shown = session_->doc().shown(session_->doc().active());
        if (shown && layer->group && tools_->tool == Tool::Remove && !tools_->remove.allLayers) {
            emit refused(tr("Le calque cible n'est pas pris en charge. Créez un nouveau calque, sélectionnez Échantillonner tous les calques, puis réessayez."));
            return;
        }
        // Les Yeux rouges nomment ce que n'est pas un calque de réglage ou de filtre (PhotoCraft #12574)
        if (shown && !layer->group && tools_->tool == Tool::RedEye) {
            emit refused(tr("Impossible d'utiliser l'outil Yeux rouges : la cible n'est pas un calque de pixels."));
            return;
        }
        // Le Correcteur ne nomme le groupe comme source que s'il en lit les pixels : Echantillonnée, Calque actif et un point
        // défini dans la source de duplication active (PhotoCraft #13090)
        const bool healsGroup = tools_->tool == Tool::Healing && !tools_->heal.usePattern && tools_->heal.sample == CloneSample::Current &&
                                tools_->clone.slot().source && tools_->clone.slot().owner;
        refuse(tools_->tool, !shown                                   ? Refusal::Hidden
                             : !layer->group                          ? Refusal::Content
                             : tools_->tool == Tool::ColorReplacement ? Refusal::TargetGroup
                             : tools_->tool == Tool::CloneStamp || healsGroup ? Refusal::SourceGroup
                                                                      : Refusal::Group);
        return;
    }
    const bool removes = tools_->tool == Tool::Remove && !eraserTip && session_->removeFillsPixels(); // les pixels, pas le masque choisi
    const auto wrongFormat = [&] {
        if ((!tools_->painting() && !fills) || (session_->grayTarget() && !removes)) return false;
        const QString why = formatRefusal(tools_->tool, session_->doc().color.format);
        if (why.isEmpty() || (tools_->tool == Tool::PatternStamp && ownPalette())) return false;
        emit refused(why);
        return true;
    };
    // Le Tampon de motif dit d'abord que le calque est masqué ou verrouillé (PhotoCraft #12886)
    const bool layerFirst = tools_->tool == Tool::PatternStamp;
    if (!layerFirst && wrongFormat()) return;
    // Calque masqué (une couche alpha ciblée n'en a pas), puis verrous
    // La Gomme ordinaire peint le masque d'un groupe ou un masque filtrant sous un groupe masqué : seul l'œil du calque compte
    // (PhotoCraft #28515)
    const bool erasesMask = (eraserTip || tools_->tool == Tool::Eraser) && !takesHistory(mods, eraserTip) && layer->visible &&
                            (session_->editingFilterMask() || (layer->group && session_->editingMask()));
    // Densité − et + de même sur les pixels d'un calque de pixels, sans Alt (PhotoCraft #33248, #33523)
    const bool tones = !eraserTip && (tools_->tool == Tool::Dodge || tools_->tool == Tool::Burn) && !(mods & Qt::AltModifier) && layer->visible &&
                       !session_->grayTarget() && layer->hasPixels() && !layer->text && !layer->smart && !layer->shape && !layer->fill;
    const bool ownEye = erasesMask || tones;
    if ((tools_->painting() || fills) && session_->alphaTarget() < 0 && !ownEye && !session_->doc().shown(session_->doc().active())) {
        refuse(tools_->tool, Refusal::Hidden);
        return;
    }
    if ((tools_->painting() || fills) && !removes && session_->editingDynamicMask()) return emit brushRasterizationRequested(); // le convertir en masque peint ?
    if ((tools_->painting() || fills) && (removes ? layer->pixelsLocked() : session_->targetLocked()) && (eraserTip || !brushesNewLayer())) {
        refuse(tools_->tool, Refusal::Locked);
        return;
    }
    if (layerFirst && wrongFormat()) return;
    if ((tools_->painting() || fills) && session_->refusedBeforeClip(removes)) return;
    if ((tools_->painting() || fills) && !session_->grayTarget() && (filled || layer->text || layer->smart) && (eraserTip || !brushesNewLayer()) &&
        asksPixels(*layer, eraserTip))
        return;
    // La Forme d'historique dit d'abord ce qui vaut pour le calque actif (PhotoCraft #33975)
    if (several && tools_->tool == Tool::HistoryBrush) {
        refuse(tools_->tool, Refusal::Several);
        return;
    }
    // Remplacement de couleur : seulement quand tous les calques choisis sont des pixels affichés et non verrouillés (PhotoCraft #33324)
    if (several && tools_->tool == Tool::ColorReplacement && !eraserTip && !session_->grayTarget() && session_->allColorsTargeted() &&
        std::ranges::all_of(session_->doc().selectedLayers(), [this](int i) {
            const img::Layer& l = session_->doc().layer(i);
            return l.hasPixels() && !l.text && !l.smart && !l.shape && !l.fill && !l.pixelsLocked() && session_->doc().shown(i);
        })) {
        refuse(tools_->tool, Refusal::Several);
        return;
    }
    if (tools_->tool == Tool::RedEye) {
        // Un clic, ou un rectangle tracé autour de l'œil (Photoshop) : appliqué au relâchement
        // Le mode d'abord : ces trois n'ont pas la pupille rouge que l'outil cherche (PhotoCraft #12575)
        if (const auto mode = session_->doc().color.format.mode; mode == img::ColorMode::Cmyk || mode == img::ColorMode::Grayscale || mode == img::ColorMode::Indexed) {
            emit refused(tr("L'outil Yeux rouges ne fonctionne que dans les modes en couleurs, pas en CMJN, en niveaux de gris ni en couleurs indexées. Convertissez l'image en couleurs RVB pour l'utiliser."));
            return;
        }
        if (session_->grayTarget()) {
            emit refused(tr("Impossible d'utiliser l'outil Yeux rouges : la cible n'est pas un calque de pixels."));
            return;
        }
        if (session_->doc().selectedLayers().size() > 1) {
            emit refused(tr("Impossible d'utiliser l'outil Yeux rouges : plusieurs calques sont sélectionnés."));
            return;
        }
        drag_ = Drag::RedEye;
        objStart_ = objEnd_ = docPos;
        lastPos_ = pos;
        return;
    }
    if (tools_->tool == Tool::MagicEraser) {
        if (session_->inQuickMask()) { // PhotoCraft #31477
            emit refused(tr("La Gomme magique ne fonctionne pas sur les couches. Quittez le mode Masque, puis cliquez à nouveau."));
            return;
        }
        if (session_->grayTarget()) {
            emit message(tr("La gomme magique ne peut pas effacer un masque ou une couche alpha."));
            return;
        }
        const MagicEraserSettings& m = tools_->magicEraser;
        const QPoint at(static_cast<int>(std::floor(docPos.x())), static_cast<int>(std::floor(docPos.y())));
        session_->magicEraser(at, m.tolerance, m.antialias, m.contiguous, m.allLayers, m.opacity, session_->docColor(toRgba8(tools_->background)));
        return;
    }
    if (tools_->tool == Tool::PaintBucket || tools_->tool == Tool::Gradient) {
        if (tools_->tool == Tool::Gradient) {
            drag_ = Drag::Gradient;
            gradientStarted_ = false;
            gradientLive_ = gradientNewLine_ = false; // Dégradé classique : les pixels sont peints
            return;
        }
        const BucketSettings& b = tools_->bucket;
        if (b.mode == img::BlendMode::Clear && session_->doc().color.format.mode == img::ColorMode::Indexed && !session_->grayTarget()) {
            emit refused(tr("Le mode Effacer du Pot de peinture est indisponible en couleurs indexées. Convertissez l’image en couleurs RVB pour effacer des pixels."));
            return;
        }
        drag_ = Drag::Bucket; // il remplit au relâchement, là où il a été appuyé (PhotoCraft #17744)
        return;
    }
    if (!tools_->painting()) return;
    if (strokeContinues() && (mods & Qt::ShiftModifier) && !(mods & Qt::AltModifier) && tools_->tool != Tool::ArtHistoryBrush) {
        // Maj + clic : le trait part de la fin du précédent et va droit au clic
        const StrokePoint from = *lineStart();
        strokeEnd_.reset();
        {
            const QScopedValueRollback<bool> connecting(connecting_, true);
            // La ligne part avec l'inclinaison où le stylet a fini, comme avec sa pression ; la rotation est celle du clic (PhotoCraft #28524)
            const QScopedValueRollback<img::PenPose> pose(pose_);
            pose_.tiltX = from.tiltX;
            pose_.tiltY = from.tiltY;
            const bool erases = (eraserTip || tools_->tool == Tool::Eraser) && !takesHistory(mods, eraserTip);
            pointerPress(fromDoc(from.at), erases ? from.tapEnd.value_or(from.pressure) : from.pressure, button, mods & ~Qt::ShiftModifier, eraserTip);
        }
        lastPos_ = pos;
        if (drag_ != Drag::Paint) {
            strokeEnd_ = from;
            return;
        }
        if (strokeUndo_) strokeUndo_->end = from;
        lineStroke_ = true;
        strokeLast_ = docPos;
        strokePlaced_ = pencilGuides(docPos);
        paintSegment(static_cast<float>(strokePlaced_.x()), static_cast<float>(strokePlaced_.y()), static_cast<float>(pressure), pose_);
        return;
    }
    if (tools_->tool == Tool::Brush && !eraserTip && !session_->grayTarget() && (layer->text || layer->smart)) {
        // L’insertion peut déplacer tous les calques. Reprendre la cible avant de créer le trait.
        session_->beginBrushLayer();
        layer = session_->doc().activeLayer();
        if (!layer) return;
    }
    // La fin du trait précédent, d'où part une ligne, est déjà sur son repère
    const QPointF place = strokePlaced_ = connecting_ || eraserTip ? docPos : pencilGuides(docPos);
    smoothStart_.x = place.x();
    smoothStart_.y = place.y();
    startTape(place, pressure, mods, eraserTip);
    std::optional<PenTap> tap;
    // Un trait qui s'accumule sur place a déjà plusieurs points ; Maj + clic en a deux
    if (const img::Plane* target = session_->paintTarget(); target && pose_.pen && !connecting_ && tools_->tool != Tool::ArtHistoryBrush &&
                                                            !(eraserTip ? tools_->eraser : tools_->activeBrush()).buildUp)
        tap = PenTap{place, pressure, pressure, mods, eraserTip, pose_, target->pixels,
                     tools_->tool == Tool::MixerBrush ? std::optional(tools_->mixerState) : std::nullopt, {}, {}, {}};
    if (tap) tap->clock.start(), tap->read(pressure);
    if (tap) session_->onJointAlpha([&] { tap->joint.emplace(session_->alphaTarget(), session_->paintTarget()->pixels); });
    inkReplay_ = session_->allInks();
    if (inkReplay_ && tap) session_->otherInks([&] { tap->joint.emplace(session_->alphaTarget(), session_->paintTarget()->pixels); });
    inkLoad_ = inkReplay_ && tools_->tool == Tool::MixerBrush ? std::optional(tools_->mixerState) : std::nullopt;
    beginPaint(layer, place, pressure, mods, eraserTip);
    if (drag_ == Drag::Paint) penTap_ = std::move(tap);
    else tape_.reset();
}

// Le contour d’un tracé entre ici directement, sans passer par les gestes et modificateurs du pointeur.
// Tous ces outils ne lisent que leur cible et des copies prises avant le trait : l'image peut changer sous eux, et suivre le
// masque filtrant (beginLiveFilterMask, une fois ces copies faites)
Tool CanvasWidget::retouchTool(Qt::KeyboardModifiers mods) const
{
    const Tool tool = tools_->tool;
    if (!(mods & Qt::AltModifier)) return tool;
    if (tool == Tool::Dodge) return Tool::Burn;
    if (tool == Tool::Burn) return Tool::Dodge;
    if (tool == Tool::Blur) return Tool::Sharpen;
    if (tool == Tool::Sharpen) return Tool::Blur;
    return tool;
}

PaintPlan CanvasWidget::retouchPlan(const img::Layer& layer, Qt::KeyboardModifiers mods) const
{
    // Outils de retouche. Alt échange Densité − et +, Goutte d'eau et Netteté ; avec le Doigt, il donne la
    // peinture au doigt, comme dans Photoshop
    const Tool tool = retouchTool(mods);
    const bool alt = mods & Qt::AltModifier;
    PaintPlan plan;
    plan.kind = PaintPlan::Kind::Retouch;
    const RetouchToolSettings& own = tools_->retouchSettings(tools_->tool);
    img::RetouchSettings& rs = plan.retouch = own.retouch;
    rs.kind = defaultRetouch(tool).retouch.kind;
    rs.altSwap = tool != tools_->tool && (tool == Tool::Dodge || tool == Tool::Burn);
    if (tool == Tool::Sharpen) rs.protectDetail = tools_->retouchSettings(tool).retouch.protectDetail;
    if (tools_->tool == Tool::Smudge && alt) rs.fingerPainting = !rs.fingerPainting;
    rs.finger = session_->docColor(toToolColor(tools_->foreground));
    rs.swatch = session_->docColor(toRgba8(tools_->background));
    if (session_->grayTarget()) {
        rs.finger = session_->targetColor(rs.finger);
        rs.singleChannel = true;
        rs.ink = session_->spotTarget() && (rs.kind == img::RetouchKind::Dodge || rs.kind == img::RetouchKind::Burn);
    }
    rs.toneTarget = session_->alphaTarget() >= 0 ? (session_->spotTarget() ? img::ToneTarget::Other : img::ToneTarget::Alpha)
                    : session_->editingFilterMask() ? img::ToneTarget::Other
                    : session_->editingMask()       ? img::ToneTarget::LayerMask
                    : session_->doc().color.format.mode == img::ColorMode::Rgb && std::popcount(unsigned(session_->colorTarget())) == 1 ? img::ToneTarget::OneChannel
                                                                                                                              : img::ToneTarget::Pixels;
    rs.someChannels = (rs.kind == img::RetouchKind::Dodge || rs.kind == img::RetouchKind::Smudge) && !session_->grayTarget() && !session_->allColorsTargeted();
    plan.brush = own.brush;
    plan.keepAlpha = tool != Tool::BackgroundEraser && !session_->grayTarget() && layer.transparencyLocked();
    plan.seesAll = own.allLayers && !session_->grayTarget() && (rs.kind == img::RetouchKind::Blur || rs.kind == img::RetouchKind::Sharpen || rs.kind == img::RetouchKind::Smudge);
    return plan;
}

// Le motif d'un trait. dabs (« Impressionniste ») : chaque tampon en prend une seule couleur ; la source reste alors vide
std::function<img::PixelSource(const img::Rect*)> CanvasWidget::patternInk(const img::Pattern& pattern, const img::PatternPlacement& place, const std::shared_ptr<const img::DocumentColor>& exact, bool mask,
                                                                          bool quiet, QString* key, std::function<void(img::BrushStroke&)>* dabs)
{
    // L'appui s'en sert aussitôt ; l'aperçu garde une copie, la même tant que le motif ne change pas
    const std::shared_ptr<const img::Pattern> kept = quiet ? previewPattern(pattern) : std::shared_ptr<const img::Pattern>(std::shared_ptr<void>(), &pattern);
    *key = QStringLiteral("%1/%2/%3/%4/%5/%6").arg(quintptr(kept.get())).arg(place.x).arg(place.y).arg(place.scale).arg(place.angle).arg(dabs != nullptr);
    if (!dabs) {
        const auto made = quiet ? previewSource(*key + (mask ? QStringLiteral("/m") : QString()) + QString::number(session_->changes()), [kept, place, exact, mask] { return img::patternSource(*kept, place, exact, mask); }) : nullptr;
        if (made) return [made](const img::Rect*) { return made->get(); };
        return [kept, place, exact, mask](const img::Rect*) { return img::patternSource(*kept, place, exact, mask); };
    }
    *dabs = [kept, place, exact, mask](img::BrushStroke& stroke) {
        // Un masque prend le gris du motif, opaque
        const auto sampler = std::make_shared<const img::PatternSampler>(*kept, place, exact.get());
        const auto paintOf = [mask](img::Rgba8 c) {
            if (!mask || c.a == 0) return c;
            const auto un = [&c](uint8_t v) { return static_cast<uint8_t>(std::min(255, (v * 255 + c.a / 2) / c.a)); };
            return img::maskGray({un(c.r), un(c.g), un(c.b), 255});
        };
        img::BrushStroke::ExactDabColor deep;
        if (exact)
            deep = [sampler, mask, alpha = exact->format.colors()](float x, float y, float* px) {
                sampler->dabRead(x, y, px);
                if (mask && px[alpha] > 0) px[alpha] = 1;
            };
        stroke.setDabColor([sampler, paintOf](float x, float y) { return paintOf(sampler->dabColor(x, y)); }, deep);
    };
    return {};
}

std::optional<PaintPlan> CanvasWidget::clonePlan(const img::Layer& layer, const img::Plane& destination, QPointF docPos, bool quiet, QPointF* offset)
{
    const bool healing = tools_->tool == Tool::Healing;
    const CloneSettings& c = tools_->clone;
    const bool patternSource = healing && tools_->heal.usePattern; // source « Motif » : pas de point source
    const CloneSlot& slot = c.slot();
    auto* sourceSession = qobject_cast<Session*>(slot.owner.data());
    if (!patternSource && (!slot.source || !sourceSession)) {
        if (!quiet)
            emit message(healing ? tr("Impossible d'utiliser l'outil Pinceau correcteur : la zone à dupliquer n'est pas définie (cliquez en appuyant sur "
                                      "Alt pour définir un point source).")
                                 : tr("Impossible d'utiliser l'outil Tampon de clonage : la zone à dupliquer n'est pas définie (cliquez en "
                                      "appuyant sur Alt pour définir un point source)."));
        return {};
    }
    PaintPlan plan;
    // Décalage : depuis le point source au premier trait ; « Aligné » le garde pour les traits suivants
    const bool aligned = healing ? tools_->heal.aligned : c.aligned;
    const std::optional<QPointF>& kept = healing ? tools_->heal.offset : slot.offset;
    const bool mask = session_->grayTarget();
    // La source est figée au début du trait : ce qui vient d'être peint n'est pas redupliqué
    if (patternSource) {
        // Motif répété depuis l'origine du document (« Aligné ») ou depuis le début du trait
        const img::PatternPlacement place{.x = aligned ? 0 : std::floor(docPos.x()), .y = aligned ? 0 : std::floor(docPos.y())};
        plan.source = patternInk(tools_->pattern, place, destination.pixels.color(), mask, quiet, &plan.sourceKey);
        plan.sourceOf = [source = plan.source](const img::Plane&) { return source(nullptr); };
    } else {
        const QPointF off = aligned && kept ? *kept : docPos - *slot.source, anchor = *slot.source + off;
        if (offset) *offset = off;
        const CloneSample sample = healing ? tools_->heal.sample : c.sample;
        const bool ignoreAdjustments = healing ? tools_->heal.ignoreAdjustments : c.ignoreAdjustments;
        std::function<PixelReader(const img::Rect*)> read;
        if (sample == CloneSample::Current) {
            if (const PixelReader current = cloneReader(sourceSession, sample, ignoreAdjustments)) read = [current](const img::Rect*) { return current; };
        } else if (std::optional<img::Document> doc = cloneComposite(sourceSession, sample, ignoreAdjustments)) {
            read = [doc = std::make_shared<const img::Document>(std::move(*doc))](const img::Rect* r) { return PixelReader::of(r ? img::mergedPart(*doc, *r) : img::mergedPlane(*doc)); };
        }
        if (!read) {
            if (!quiet) emit message(cloneSourceHint());
            return {};
        }
        CloneSlot how = slot;
        how.owner.clear(); // un autre fil peut lire le reste
        if (patternPreview_)
            read = [read = std::move(read), w = sourceSession->doc().width(), h = sourceSession->doc().height()](const img::Rect*) { return tiledReader(read(nullptr), w, h); };
        plan.source = [read = std::move(read), how, anchor](const img::Rect* reach) {
            if (!reach) return cloneMapping(read(nullptr), how, anchor);
            const img::Rect from = cloneReach(how, anchor, *reach);
            return cloneMapping(read(&from), how, anchor);
        };
        if (sourceSession != session_) plan.sourceOf = [source = plan.source](const img::Plane&) { return source(nullptr); };
        else if (sample == CloneSample::Current) plan.sourceOf = [how, anchor, tile = patternPreview_, w = session_->doc().width(), h = session_->doc().height()](const img::Plane& p) {
            return cloneMapping(tile ? tiledReader(PixelReader::of(p), w, h) : PixelReader::of(p), how, anchor);
        };
        if (quiet) {
            const auto m = slot.matrix();
            plan.sourceKey = QStringLiteral("%1/%2/%3/%4/").arg(quintptr(sourceSession)).arg(sourceSession->changes()).arg(int(sample)).arg(ignoreAdjustments) +
                             QStringLiteral("%1/%2/%3/%4/%5/%6/%7/%8").arg(slot.source->x()).arg(slot.source->y()).arg(anchor.x()).arg(anchor.y()).arg(m[0]).arg(m[1]).arg(m[2]).arg(m[3]);
        }
    }
    plan.brush = healing ? tools_->heal.brush : c.brush;
    // Aperçu du motif : de tous les outils, le Tampon et le Correcteur seuls passent d'un bord à l'autre (PhotoCraft #8883)
    if (patternPreview_) {
        plan.copies = tileCopies(session_->doc().bounds(), docPos, plan.brush.size);
        plan.sourceKey += QStringLiteral("/motif");
    }
    plan.brush.mode = usableMode(plan.brush.mode, session_->targetHasTransparency(), !mask);
    plan.keepAlpha = !mask && layer.transparencyLocked();
    plan.ink = !healing && session_->spotTarget();
    if (healing) {
        plan.kind = PaintPlan::Kind::Heal;
        plan.healMode = std::exchange(plan.brush.mode, img::BlendMode::Normal);
        plan.healReplace = tools_->heal.replace;
        plan.color = img::Rgba8{255, 255, 255, 255};
    } else {
        plan.color = img::Rgba8{0, 0, 0, 255};
    }
    return plan;
}

// Tous ses pixels sont-ils là, aucun sur le disque de travail ?
static bool inMemory(const img::Plane* plane)
{
    return !plane || std::ranges::none_of(plane->pixels.tiles(), [](const auto& t) { return t.second && t.second->away; });
}

std::optional<CanvasWidget::HistoryInk> CanvasWidget::historyInk(const img::Layer& layer, bool art, bool erases, bool quiet)
{
    const img::History& h = session_->history();
    const QString who = erases ? tr("la gomme") : art ? tr("la forme d'historique artistique") : tr("la forme d'historique");
    // La source choisie dans le panneau Historique a été supprimée : rien à peindre (PhotoCraft #12850)
    if (!h.hasSource()) {
        if (!quiet) emit refused(tr("Impossible d'utiliser %1, car aucun état d'historique n'a été désigné comme source de peinture.").arg(who));
        return {};
    }
    const img::Document& doc = session_->doc();
    const img::PixelFormat now = doc.color.format, then = h.sourceFormat();
    const bool otherMode = now.mode != then.mode, pixels = !session_->grayTarget();
    // L’arrière-plan RVB seul prime aussi sur une différence de dimensions de la source (#18504).
    const bool background16 = art && !otherMode && now.mode == img::ColorMode::Rgb && now.sample == img::SampleType::U16 &&
                              doc.layerCount() == 1 && doc.layer(0).background;
    if (!background16 && (h.sourceWidth() != doc.width() || h.sourceHeight() != doc.height())) {
        if (!quiet) emit message(tr("Impossible d'utiliser %1, car la taille de la zone de travail ne correspond pas à celle de l'état "
                        "d'historique.").arg(who));
        return {};
    }
    // Mode et profondeur de l'état source (refus de PhotoCraft, relevés dans Photoshop)
    QString why;
    if (art) {
        if (otherMode) why = tr("le mode de couleur actuel ne correspond pas à celui de l'état d'historique");
        else if (pixels && now.mode == img::ColorMode::Indexed) why = tr("il est impossible de peindre dans le mode de couleur actuel");
        else if (now.sample == img::SampleType::F32) why = tr("elle ne fonctionne pas avec les images 32 bits par couche (convertissez l'image en 8 ou 16 bits par couche)");
        else if (now.sample == img::SampleType::U16) {
            const bool single = now.mode != img::ColorMode::Rgb && doc.layerCount() == 1 && then.sample == now.sample;
            why = background16 || single ? art16Reason() : tr("les pixels de ce calque ne sont pas directement modifiables");
        }
    } else if (erases) {
        if (otherMode) {
            if (!quiet) emit refused(tr("Choisissez une source d'historique dans le mode de couleur actuel pour utiliser Effacer de l'historique."));
            return {};
        }
    } else if (otherMode && ((then.mode == img::ColorMode::Rgb && now.mode == img::ColorMode::Grayscale && now.sample == then.sample) ||
                             now.mode == img::ColorMode::Indexed || now.mode == img::ColorMode::Bitmap)) {
        why = tr("le mode de couleur actuel ne correspond pas à celui de l'état d'historique");
    } else if (!otherMode && now.sample != then.sample) {
        why = tr("la profondeur actuelle ne correspond pas à celle de l'état d'historique");
    } else if (now.mode == img::ColorMode::Indexed || now.mode == img::ColorMode::Bitmap) {
        // Les modes grisés de sa liste (PhotoCraft #12849)
        const img::BlendMode m = tools_->historyBrush.mode;
        if (m == img::BlendMode::Behind || std::ranges::count(img::greyedModes(now), m)) why = tr("ce mode de fusion n'est pas disponible dans le mode de couleur actuel");
    }
    if (!why.isEmpty()) {
        if (!quiet) emit refused(tr("Impossible d'utiliser %1, car %2.").arg(who, why));
        return {};
    }
    const img::Plane* src = session_->historyPaintSource(erases, art);
    // L'aperçu ne relit pas une source partie sur le disque
    if (quiet ? !inMemory(src) || !inMemory(h.sourceBackground()) : !session_->readHistorySource(erases, art)) return {};
    bool remapped = false;
    HistoryInk ink;
    if (!art) ink.indexed = session_->historyIndexedSource(erases, &remapped);
    if (!src && !remapped) {
        if (erases && !quiet) { // une alerte, qui distingue ce qui manque (PhotoCraft #28514, #28521)
            const bool mask = session_->editingFilterMask() || (session_->editingMask() && h.sourceLayer(layer.uid));
            emit refused(session_->alphaTarget() >= 0 ? tr("Impossible d'effacer de l'historique, car l'état source ne contient pas de couche correspondante.")
                         : mask                       ? tr("Impossible d'effacer de l'historique, car l'état source ne contient pas de masque correspondant.")
                                                      : tr("Impossible d'effacer de l'historique, car l'état source ne contient pas de calque correspondant."));
            return {};
        }
        const bool missingChannel = session_->alphaTarget() >= 0 || (session_->editingMask() && h.sourceLayer(layer.uid));
        if (quiet) return {};
        const QString text = (missingChannel ? tr("Impossible d'utiliser %1, car l'état d'historique ne contient pas de couche correspondante.")
                                             : tr("Impossible d'utiliser %1, car l'état d'historique ne contient pas de calque correspondant.")).arg(who);
        // La Forme d'historique artistique alerte, sauf sur une couche alpha enregistrée (PhotoCraft #18337, #32243)
        if (art && (session_->alphaTarget() < 0 || session_->inQuickMask())) emit refused(text);
        else emit message(text);
        return {};
    }
    if (src) ink.snap = *src;
    if (remapped) ink.source = [from = ink.indexed](int x, int y) { return from->at(x, y); };
    else ink.source = PixelReader::of(ink.snap);
    return ink;
}

// Ce que l'outil ne fait pas sur toutes les encres d'un document Multicouche à la fois ; vide : il les peint (PhotoCraft #17684, #18510)
QString CanvasWidget::inkRefusal(Tool tool, Qt::KeyboardModifiers mods, bool eraserTip) const
{
    if (!session_->allInks()) return {};
    if (tool == Tool::ArtHistoryBrush && !eraserTip)
        return tr("Impossible d'utiliser %1, car %2.").arg(tr("la forme d'historique artistique"), tr("elle ne peint que dans une couche ou dans toutes les couches par défaut"));
    if ((tool != Tool::Eraser && !eraserTip) || takesHistory(mods, eraserTip)) return {};
    if (session_->doc().color.format.sample != img::SampleType::U8) return tr("L'image d'un document Multicouche est dans ses couches : ciblez une couche pour la modifier.");
    if (activeSymmetry()) return tr("La Gomme ne peint pas avec la Symétrie dans un document Multicouche : désactivez la Symétrie ou ciblez une seule couche.");
    if (tools_->eraser.buildUp) return tr("La Gomme ne s'accumule pas dans un document Multicouche : désactivez l'effet d'aérographe ou ciblez une seule couche.");
    return {};
}

bool CanvasWidget::takesHistory(Qt::KeyboardModifiers mods, bool eraserTip) const
{
    if (tools_->tool == Tool::HistoryBrush && !eraserTip) return true;
    if (!eraserTip && tools_->tool != Tool::Eraser) return false;
    // « Effacer de l'historique » grisé (l'état source n'a pas ce calque, ou une autre taille d'image) : la gomme efface ;
    // Alt reçoit l'alerte, que la case soit cochée ou non (PhotoCraft #17691, #17692)
    const bool alt = mods & Qt::AltModifier;
    return session_->historyHasActiveLayer() ? tools_->eraseToHistory != alt : alt;
}

PaintPlan CanvasWidget::strokePlan(const img::Layer& layer, const img::Plane& destination, QPointF docPos, bool eraserTip, const img::PixelSource& history,
                                   quint64 seed, bool quiet, double pressure)
{
    const bool byKey = !eraserTip && tools_->erasesByKey(); // la forme de l'outil, sans le mode de la Gomme
    const bool erases = eraserTip || byKey || tools_->tool == Tool::Eraser;
    // Sur un masque, le pinceau peint le gris de la couleur de premier plan, la gomme celui de l'arrière-plan
    const bool mask = session_->grayTarget();
    // Le Crayon écrit sur un masque le gris exact de la couleur ; la Dynamique de la couleur tire d'abord la sienne des
    // couleurs choisies, puis chaque résultat prend ce gris (PhotoCraft #28555, #28556)
    const bool pencil = tools_->tool == Tool::Pencil && !erases, pencilMask = pencil && session_->pencilMaskTarget();
    // Une seule couche de couleur : le Crayon y met aussi un niveau de gris (#28557, #28558)
    const int component = pencil ? session_->singleComponent() : -1;
    const bool componentGray = component >= 0 && session_->doc().color.format.mode == img::ColorMode::Rgb;
    // Un ton direct ou une encre, au Pinceau aussi (#28467)
    const bool spot = !erases && (pencil || tools_->tool == Tool::Brush) && session_->spotTarget();
    const bool dynamicGray = (pencilMask || componentGray || spot) && tools_->strokeBrush().colorDynamics.enabled;
    const bool rawColors = (pencilMask || component >= 0 || spot) && tools_->strokeBrush().colorDynamics.enabled;
    const auto plainOf = [this, pencil, componentGray](const QColor& c) {
        if (componentGray) return session_->pencilComponentColors()(toToolColor(c));
        if (tools_->tool == Tool::Brush) return session_->brushColor(toToolColor(c));
        return pencil ? session_->pencilColor(toToolColor(c)) : session_->targetColor(toToolColor(c));
    };
    // Toutes les encres d'un document 8 bits : la densité du gris que donne la couleur, une fois en Normal et en Fondu, toujours pour la
    // Gomme (PhotoCraft #17684, #27178)
    const img::BlendMode laid = eraserTip ? img::BlendMode::Normal : usableMode(tools_->strokeBrush().mode, false, false);
    const bool density = session_->allInks() && !history && session_->doc().color.format.sample == img::SampleType::U8 &&
                         (erases || ((tools_->tool == Tool::Brush || tools_->tool == Tool::Pencil) && (laid == img::BlendMode::Normal || laid == img::BlendMode::Dissolve)));
    const auto targetOf = [&, plainOf](const QColor& c) { return density ? session_->inkDensity(toToolColor(c)) : plainOf(c); };
    img::ToolColor color = density && erases ? targetOf(tools_->background) : erases && mask ? session_->eraserColor(toToolColor(tools_->background)) : targetOf(tools_->foreground);
    bool toBackground = false;
    // Le Crayon écrit telle quelle une couleur choisie en Lab, même hors du sRVB, dans l'image Lab 8 ou 16 bits (PhotoCraft #28551)
    const bool ownLab = pencil && !mask && session_->allColorsTargeted() && session_->doc().color.format.mode == img::ColorMode::Lab &&
                        session_->doc().color.format.sample != img::SampleType::F32;
    const auto pickedOf = [&](bool background) { return ownLab ? tools_->pickedValues(background, img::ColorMode::Lab) : std::nullopt; };
    // Crayon, « Effacement automatique » : un trait qui part d'un pixel de la couleur de premier plan peint la
    // couleur d'arrière-plan (règle de PhotoCraft : couleur exacte d'un pixel visible)
    const std::optional<AutoEraseChain> chain = quiet ? autoEraseChain_ : std::exchange(autoEraseChain_, std::nullopt);
    if (tools_->tool == Tool::Pencil && tools_->autoErase && !erases) {
        const img::Plane& target = destination;
        const int x = static_cast<int>(std::floor(docPos.x())) - target.x, y = static_cast<int>(std::floor(docPos.y())) - target.y;
        const img::Rgba8 p = target.pixels.pixel(x, y);
        const auto unpremultiply = [&p](uint8_t c) { return p.a ? static_cast<uint8_t>(std::min(255, (c * 255 + p.a / 2) / p.a)) : uint8_t(0); };
        AutoEraseChain now{layer.uid, mask, false, tools_->foreground, tools_->background, session_->samplers().size(), tools_->autoEraseTurns};
        const img::BlendMode kind = usableMode(tools_->pencil.mode, session_->targetHasTransparency(), !mask);
        const bool plainMode = kind != img::BlendMode::Behind && kind != img::BlendMode::Clear;
        // En Lab 8 bits, un seul niveau est celui de la couleur, le plus proche ; le Crayon peut en écrire un autre (#28550). En 16 bits
        // aussi, pour les traits mesurés : sans sélection, hors des modes Derrière et Effacer, à pleine pression (#32220)
        const auto exact = target.pixels.color();
        const bool levels = exact && !mask && exact->format.mode == img::ColorMode::Lab &&
                            (exact->format.sample == img::SampleType::U8 || (exact->format.sample == img::SampleType::U16 && plainMode &&
                             !session_->doc().hasSelection() && !(pose_.pen && pressure < 1)));
        // Une ou deux couches de couleur ciblées : elles seules se comparent, telles que le document les garde (#28558)
        const unsigned targeted = mask || session_->allColorsTargeted() ? 0 : session_->colorTarget();
        if (targeted && std::popcount(targeted) <= 2) {
            const img::DocumentColor& format = session_->doc().color;
            std::array<float, 5> px{static_cast<float>(unpremultiply(p.r)) / 255.f, static_cast<float>(unpremultiply(p.g)) / 255.f, static_cast<float>(unpremultiply(p.b)) / 255.f};
            if (exact) img::readNative(target.pixels, *exact, {x, y, 1, 1}, px.data());
            img::PaintColor wanted = img::PaintColor::fromTool(exact ? *exact : format, color);
            if (component >= 0 && !componentGray)
                if (const auto level = img::pencilComponentLevel(format, toToolColor(tools_->foreground), component)) wanted.native.fill(*level);
            now.background = p.a > 0 && img::componentsMatch(exact ? *exact : format, px.data(), wanted, targeted);
        } else if (levels) {
            std::array<float, 4> px;
            img::readNative(target.pixels, *exact, {x, y, 1, 1}, px.data());
            // Une couleur choisie en Lab se reconnaît telle que l'écrit le Crayon et telle que la posent Remplir et le Pinceau ; en
            // 8 bits, aussi au niveau qu'un pixel couvert en entier en a pris (PhotoCraft #28551)
            const auto own = pickedOf(false);
            const auto matches = [&](img::PaintColor wanted) {
                if (img::lab8Matches(exact->format.sample, px.data(), img::lab8Nearest(wanted))) return true;
                if (!own) return false;
                img::lab8Levels(*exact, wanted);
                if (!wanted.covered) return false;
                std::array<uint8_t, 3> stored;
                for (size_t i = 0; i < 3; ++i) stored[i] = static_cast<uint8_t>(std::lround((*wanted.covered)[i] * 255));
                return img::lab8Matches(exact->format.sample, px.data(), stored);
            };
            img::PaintColor wanted = img::PaintColor::fromTool(*exact, color);
            now.background = p.a > 0 && matches(wanted);
            if (own && p.a > 0 && !now.background) {
                std::copy_n(own->begin(), 3, wanted.native.begin());
                now.background = matches(wanted);
            }
        } else if (const auto own = pickedOf(false); own && exact) {
            // Traits non mesurés en Lab 16 bits : les valeurs mêmes, car hors du sRVB deux couleurs Lab se lisent dans le même RVB
            std::array<float, 5> px;
            img::readNative(target.pixels, *exact, {x, y, 1, 1}, px.data());
            img::PaintColor wanted = img::PaintColor::fromTool(*exact, color);
            now.background = p.a > 0 && img::componentsMatch(*exact, px.data(), wanted, 7);
            std::copy_n(own->begin(), 3, wanted.native.begin());
            now.background = p.a > 0 && (now.background || img::componentsMatch(*exact, px.data(), wanted, 7));
        } else {
            now.background = p.a > 0 && unpremultiply(p.r) == color.r && unpremultiply(p.g) == color.g && unpremultiply(p.b) == color.b;
        }
        if (connecting_ && chain && chain->layer == now.layer && chain->gray == now.gray && chain->fore == now.fore && chain->back == now.back &&
            chain->samplers == now.samplers && chain->turns == now.turns)
            now.background = chain->background;
        if (now.background) color = targetOf(tools_->background);
        toBackground = now.background;
        if (!quiet && plainMode && !pen_ && !activeSymmetry()) autoEraseChain_ = now;
    }
    // Pixels transparents verrouillés : l'alpha ne change pas, et la gomme peint l'arrière-plan
    // Le Crayon, seul, peint aussi les pixels transparents du calque d'index que laisse la palette Exacte : son verrou reste
    // (PhotoCraft #28573)
    // Des couches de couleur ciblées, mais pas toutes : la gomme y peint aussi l'arrière-plan, la transparence reste (PhotoCraft #20010)
    const bool someColors = erases && !mask && !history && !session_->allColorsTargeted();
    const bool keepAlpha = !mask && (layer.transparencyLocked() || someColors) && !(pencil && img::isIndexLayer(session_->doc(), session_->doc().active()));
    const img::ToolColor paint = keepAlpha && erases ? session_->eraserColor(toToolColor(tools_->background))
                                 : rawColors               ? toToolColor(toBackground ? tools_->background : tools_->foreground)
                                                           : color;
    // Le mode du pinceau, Normal à la place d'un mode que la cible ne peut pas prendre (grisé dans la barre)
    img::BrushSettings brush = eraserTip ? tools_->eraser : tools_->strokeBrush();
    brush.mode = erases ? img::BlendMode::Normal : usableMode(brush.mode, session_->targetHasTransparency(), !mask);
    if (byKey && tools_->tool == Tool::Pencil) brush.pointerGrid = !tools_->ignoreSymmetry;
    if (erases && !byKey && tools_->eraserMode == EraserMode::Pencil) {
        brush.aliased = true;
        brush.pointerGrid = !tools_->ignoreSymmetry; // un Contour du tracé suit son tracé
        if (history) brush.hardness = 1; // la gomme d’historique garde le contour dur
    }
    if (pencil) brush.pointerGrid = !tools_->ignoreSymmetry;
    if (erases && !byKey && tools_->eraserMode == EraserMode::Block) {
        // Pavé : 16 pixels d'écran, quel que soit le zoom ; taille, opacité, flux et pression ne comptent pas
        brush.square = true;
        brush.size = img::blockEdge(zoom_, devicePixelRatioF());
        brush.pressureSize = brush.pressureFlow = false;
        // Pixel par pixel : bords droits, carré entier au bout (#17666) ; sous un pixel, un pixel d'écran (#28498)
        brush.spacing = brush.size < 1 ? 1.0f / 16 : std::max(0.01f, 1 / brush.size);
    }
    // Couleurs indexées, table sans entrée transparente : la gomme qui peint l'arrière-plan est un interrupteur à 50 %
    // d'opacité, à bord net et sans lissage (sinon les bords prendraient d'autres entrées de la table) ; flux sous 100 %
    // non mesuré (PhotoCraft #17683)
    const img::DocumentColor& dc = session_->doc().color;
    if (erases && keepAlpha && !history && (byKey || tools_->eraserMode != EraserMode::Block) && dc.format.mode == img::ColorMode::Indexed && dc.table &&
        dc.table->transparent < 0 && brush.flow >= 1) {
        brush.selectionSwitch = std::exchange(brush.opacity, 1.0f);
        brush.hardness = 1;
        brush.aliased = true;
    }
    // En Bitmap, de même quel que soit le flux : la gomme ne laisse que du noir et du blanc (PhotoCraft #17702, #17703)
    if (erases && keepAlpha && !history && (byKey || tools_->eraserMode != EraserMode::Block) && dc.format.mode == img::ColorMode::Bitmap) {
        brush.selectionSwitch = std::exchange(brush.opacity, 1.0f);
        brush.hardness = brush.flow = 1;
        brush.aliased = brush.opacitySwitch = true;
    }
    // Crayon en Couleurs indexées et en Bitmap : l'opacité est un interrupteur à 50 % ; Fondu, et Obscurcir et Éclaircir en
    // Bitmap, non mesurés, gardent le mélange (PhotoCraft #25530)
    if (tools_->tool == Tool::Pencil && !erases && !mask) {
        const bool bitmap = dc.format.mode == img::ColorMode::Bitmap;
        const bool unmeasured = brush.mode == img::BlendMode::Dissolve || (bitmap && (brush.mode == img::BlendMode::Darken || brush.mode == img::BlendMode::Lighten));
        brush.opacitySwitch = !unmeasured && (bitmap || dc.format.mode == img::ColorMode::Indexed);
    }
    // L'opacité du Crayon va par pas de 1/255 à toute profondeur : 50 % vaut 128/255 (PhotoCraft #28565) ; un interrupteur la
    // compare telle quelle
    if (pencil && !brush.opacitySwitch) brush.opacity = std::round(brush.opacity * 255) / 255;
    // Pinceau dans les mêmes modes : Produit (et Obscurcir et Derrière en Couleurs indexées) peint comme Normal, et le trait
    // agit au seuil de 50 % (PhotoCraft #17602, #17604, #19259)
    if (tools_->tool == Tool::Brush && !erases && !mask && session_->allColorsTargeted() &&
        (dc.format.mode == img::ColorMode::Indexed || dc.format.mode == img::ColorMode::Bitmap)) {
        using enum img::BlendMode;
        const bool indexed = dc.format.mode == img::ColorMode::Indexed;
        if (brush.mode == Multiply || (indexed && (brush.mode == Darken || brush.mode == Behind))) brush.mode = Normal;
        img::thresholdBrush(brush);
    }
    // La Forme d'historique en Couleurs indexées et en Bitmap agit au seuil : un disque net, rien sous 50 % d'opacité, les
    // pixels entiers de la source au-dessus. Le flux est ignoré, au clic comme dans un trait (PhotoCraft #17837, #27100)
    if (history && !erases && !mask && brush.mode != img::BlendMode::Dissolve &&
        (dc.format.mode == img::ColorMode::Indexed || dc.format.mode == img::ColorMode::Bitmap)) {
        brush.aliased = brush.opacitySwitch = true;
        brush.hardness = brush.flow = 1;
    }
    brush.viewAngle = static_cast<float>(tipViewAngle());
    if (!quiet) heldTipAngle_ = brush.viewAngle;
    // Variations (Paramètres de forme) : une graine par trait ; l'arrière-plan de la Dynamique de la couleur
    brush.seed = seed;
    if (density) brush.colorDynamics.enabled = false; // elle changerait la densité en teinte
    brush.background = rawColors ? toToolColor(tools_->background) : session_->targetColor(toToolColor(tools_->background));
    PaintPlan plan;
    plan.color = paint;
    plan.erase = erases && !mask && !keepAlpha && !history;
    plan.keepAlpha = keepAlpha;
    plan.ink = session_->spotTarget();
    plan.picked = pickedOf(toBackground);
    plan.lab8 = pencil && !mask && session_->allColorsTargeted();
    plan.channelMultiply = pencil && !mask && (dc.format.mode == img::ColorMode::Cmyk || dc.format.mode == img::ColorMode::Lab) &&
                           dc.format.sample != img::SampleType::F32;
    if (dynamicGray) plan.target = componentGray ? session_->pencilComponentColors() : session_->pencilMaskColors();
    if (component >= 0 && !componentGray) {
        const QColor chosen = toBackground ? tools_->background : tools_->foreground;
        plan.level = [color = dc, component, raw = toToolColor(chosen), one = !brush.colorDynamics.enabled, factor = brush.mode == img::BlendMode::Multiply](const img::ToolColor& c) {
            return img::pencilComponentLevel(color, one ? raw : c, component, factor);
        };
        plan.sourceKey = QStringLiteral("couche %1 %2").arg(component).arg(chosen.name());
    }
    // Symétrie de peinture : le trait est aussi posé à travers ses copies
    if (tools_->symmetryTool()) plan.symmetry = activeSymmetry();
    // Derrière : l'état source passe sous les pixels du calque au lieu de les remplacer
    plan.replace = history && brush.mode != img::BlendMode::Behind;
    if (history) plan.source = [history](const img::Rect*) { return history; };
    if (tools_->tool == Tool::PatternStamp && !eraserTip) {
        // Tampon de motif : le motif répété depuis l'origine du document (« Aligné ») ou depuis celle que donne le début
        // du trait, à l'échelle et à l'angle de la barre d'options ; sur un masque, en gris
        const img::Pattern& pattern = tools_->stampPattern();
        img::PatternPlacement place{.scale = tools_->patternScale / 100.0, .angle = static_cast<double>(tools_->patternAngle)};
        if (!tools_->patternAligned) {
            // Sur la grille des pixels : un point de départ fractionnaire flouterait le motif
            place.x = img::patternStrokeOrigin(std::floor(docPos.x()), pattern.width);
            place.y = img::patternStrokeOrigin(std::floor(docPos.y()), pattern.height);
        }
        plan.source = patternInk(pattern, place, destination.pixels.color(), mask, quiet, &plan.sourceKey, tools_->patternImpressionist ? &plan.dabs : nullptr);
        plan.toneSource = true;
    }
    plan.brush = std::move(brush);
    return plan;
}

img::ArtHistorySettings CanvasWidget::artSettings() const
{
    // PhotoCraft mesure la pression sur les pixels RVB 8 bits et les modes de couleur en Lab et CMJN.
    const img::PixelFormat now = session_->doc().color.format;
    const bool pixels = !session_->grayTarget();
    img::ArtHistorySettings a;
    const img::BrushSettings& b = tools_->artHistoryBrush;
    a.size = b.size;
    a.hardness = b.hardness;
    a.opacity = b.opacity;
    a.pressureSize = pixels && now.plainRgb8() && b.pressureSize;
    a.pressureOpacity = pixels && now.plainRgb8() && b.pressureOpacity;
    a.mode = session_->artHistoryModeAllowed(b.mode) ? b.mode : img::BlendMode::Normal;
    a.area = static_cast<float>(tools_->artArea);
    a.tolerance = static_cast<float>(tools_->artTolerance) / 100.0f;
    a.style = tools_->artStyle;
    a.gray = !pixels;
    a.roundness = std::clamp(b.roundness, 0.01f, 1.0f);
    a.angle = b.angle;
    a.flipX = b.flipX;
    a.flipY = b.flipY;
    a.tip = b.tip;
    a.spacing = b.spacing;
    a.across = b.spacingEnabled ? a.roundness : 1;
    a.white = pixels && session_->allColorsTargeted();
    return a;
}

void CanvasWidget::beginPaint(img::Layer* layer, QPointF docPos, double pressure, Qt::KeyboardModifiers mods, bool eraserTip)
{
    diagnostics::record("paint.begin", session_, tools_);
    img::Plane* destination = session_->paintTarget();
    if (!destination) return;
    if (tools_->tool == Tool::ColorReplacement && !eraserTip &&
        (session_->grayTarget() || !session_->allColorsTargeted())) {
        emit message(tr("Le remplacement de couleur nécessite toutes les composantes de l'image composite."));
        return;
    }
    strokeEnd_ = StrokePoint{docPos, pressure, pose_.tiltX, pose_.tiltY};
    strokeLayers_ = img::newLayerUid();
    strokeStepsBack_ = session_->history().stepsBack();
    strokeBreaks_ = tools_->lineBreaks;
    if (tools_->retouching() && !eraserTip) {
        const PaintPlan plan = retouchPlan(*layer, mods);
        const Tool tool = retouchTool(mods);
        if (tool == Tool::BackgroundEraser) {
            // Règles de PhotoCraft : refusée sur un masque ; efface même avec les pixels transparents verrouillés ;
            // l'arrière-plan devient un calque. Une ou deux couches d'une image RVB ne suffisent pas non plus (PhotoCraft #18096)
            const img::PixelFormat format = session_->doc().color.format;
            if (session_->grayTarget() || (format.mode == img::ColorMode::Rgb && !session_->allColorsTargeted())) {
                const QString why = session_->alphaTarget() >= 0 || session_->inQuickMask()
                                        ? tr("Impossible d'utiliser la gomme d'arrière-plan, car elle ne fonctionne pas avec les couches alpha.") // (#18094)
                                        : tr("Impossible d'utiliser la gomme d'arrière-plan : les couches cibles ne couvrent pas l'image composite.");
                if (format.sample == img::SampleType::F32) emit message(why); // non mesuré
                else emit refused(why);
                return;
            }
            session_->prepareTransparency();
        }
        strokeLabel_ = toolShortName(tool);
        retouch_.emplace(*destination, plan.brush, plan.retouch, session_->doc().bounds(), session_->doc().selection(), plan.keepAlpha);
        if (plan.seesAll) retouch_->setVisible(session_->visibleImage());
        drag_ = Drag::Paint;
        session_->beginLiveFilterMask();
        session_->notifyPixels(toQRect(retouch_->begin(static_cast<float>(docPos.x()), static_cast<float>(docPos.y()), static_cast<float>(pressure), pose_)));
        if ((plan.retouch.kind == img::RetouchKind::Dodge || plan.retouch.kind == img::RetouchKind::Burn) && plan.brush.buildUp) airTimer_.start();
        return;
    }
    if ((tools_->tool == Tool::SpotHealing || tools_->tool == Tool::Remove) && !eraserTip) {
        // Correcteur localisé et Retirer : le trait est montré par-dessus l'image ; au relâchement, la zone est
        // remplie d'après son entourage (pixels d'avant le trait, ou toute l'image)
        if (tools_->tool == Tool::Remove) {
            removeLive();
            img::BrushSettings shape = tools_->remove.brush;
            shape.mode = img::BlendMode::Normal;
            heal_.emplace(Heal{img::Plane{}, img::Plane{}, {}, {}, std::nullopt, false, true});
            strokeErases_ = false;
            stroke_.emplace(heal_->mask, shape, img::Rgba8{255, 255, 255, 255}, false, session_->doc().bounds());
            drag_ = Drag::Paint;
            stroke_->begin(static_cast<float>(docPos.x()), static_cast<float>(docPos.y()), static_cast<float>(pressure), pose_);
            update();
            return;
        }
        const SpotHealSettings& sh = tools_->spotHeal;
        const bool allLayers = sh.allLayers;
        PixelReader sample = allLayers ? session_->imageSampler() : PixelReader::of(*destination);
        img::BrushSettings shape = sh.brush;
        shape.mode = img::BlendMode::Normal;
        session_->holdHeals(true);
        heal_.emplace(Heal{*destination, img::Plane{}, std::move(sample), {}, std::nullopt, true, false});
        heal_->low = heal_->high = docPos;
        if (!allLayers) heal_->sourceOf = [](const img::Plane& p) { return PixelReader::of(p); };
        heal_->coverage.emplace(heal_->mask, shape, img::Rgba8{255, 255, 255, 255}, false, session_->doc().bounds(), session_->doc().selection());
        heal_->coverage->begin(static_cast<float>(docPos.x()), static_cast<float>(docPos.y()), static_cast<float>(pressure), pose_);
        img::BrushSettings preview = shape;
        preview.opacity = 0.5f;
        strokeErases_ = false;
        strokeLabel_ = toolShortName(Tool::SpotHealing);
        stroke_.emplace(*destination, preview, img::Rgba8{40, 40, 40, 255}, false, session_->doc().bounds(), session_->doc().selection());
        stroke_->setPreserveTransparency(!session_->grayTarget() && layer->transparencyLocked());
        drag_ = Drag::Paint;
        session_->beginLiveFilterMask();
        session_->notifyPixels(toQRect(stroke_->begin(static_cast<float>(docPos.x()), static_cast<float>(docPos.y()), static_cast<float>(pressure), pose_)));
        return;
    }
    if ((tools_->tool == Tool::CloneStamp || tools_->tool == Tool::Healing) && !eraserTip) {
        const bool healing = tools_->tool == Tool::Healing;
        QPointF off;
        const std::optional<PaintPlan> plan = clonePlan(*layer, *destination, docPos, false, &off);
        if (!plan) return;
        if (!healing || !tools_->heal.usePattern) {
            CloneSlot& slot = tools_->clone.slot();
            if (healing ? tools_->heal.aligned : tools_->clone.aligned) (healing ? tools_->heal.offset : slot.offset) = off;
            cloneOffset_ = off;
            if (!healing) slot.offset = off; // le panneau montre le décalage du dernier trait
            emit cloneSourceChanged();
        }
        const img::BrushSettings& brush = plan->brush;
        strokeErases_ = false;
        strokeLabel_ = healing ? tr("Correcteur") : tr("Tampon de duplication");
        if (healing) {
            // Le pinceau ne peint que la couverture. L’aperçu et le raccord final lisent la même source figée.
            session_->holdHeals(true);
            heal_.emplace(Heal{*destination, img::Plane{}, plan->source(nullptr), plan->sourceOf, std::nullopt});
            heal_->low = heal_->high = docPos;
            stroke_.emplace(heal_->mask, brush, plan->color, false, session_->doc().bounds(), session_->doc().selection());
            if (!plan->copies.empty()) stroke_->setMirrors(plan->copies);
        } else {
            stroke_.emplace(*destination, brush, plan->color, false, session_->doc().bounds(), session_->doc().selection());
            plan->dress(*stroke_);
        }
        drag_ = Drag::Paint;
        session_->beginLiveFilterMask();
        showPaintChange(stroke_->begin(static_cast<float>(docPos.x()), static_cast<float>(docPos.y()), static_cast<float>(pressure), pose_));
        if (stroke_->holdsFirst()) showTail();
        if (brush.buildUp) airTimer_.start();
        return;
    }
    const bool byKey = !eraserTip && tools_->erasesByKey();
    strokeErases_ = eraserTip || byKey || tools_->tool == Tool::Eraser;
    if (tools_->tool == Tool::MixerBrush && !eraserTip) {
        // Alt + clic charge l'image sous la forme ou la seule couleur du point cliqué.
        const img::Plane& target = *destination;
        const auto fgc = session_->mixerColor(toToolColor(tools_->foreground));
        if (mods & Qt::AltModifier) {
            // L'image sous une forme de plus de 1 024 px ne se charge pas ; une couleur unie, oui (PhotoCraft)
            if (!tools_->mixerSolidOnly && tools_->mixerBrush.size > kMixerPreviewSize) {
                emit message(tr("Impossible de charger le pinceau : l'image sous la pointe se prélève jusqu'à 1 024 pixels."));
                return;
            }
            const std::optional<img::Plane> seen = tools_->mixerSampleAll ? std::optional(session_->visibleImage()) : std::nullopt;
            const auto read = [from = seen ? &*seen : &target](int x, int y) {
                std::array<float, 4> p{};
                img::readRgba(from->pixels, from->pixels.color().get(), {x - from->x, y - from->y, 1, 1}, p.data());
                return p;
            };
            if (tools_->mixerState.sample(read, static_cast<float>(docPos.x()), static_cast<float>(docPos.y()), tools_->mixerBrush, tools_->mixerSolidOnly, fgc,
                                          tools_->mixer.loadAfterStroke, static_cast<float>(pressure), pose_)) {
                if (tools_->mixerState.reservoir) session_->commit(tr("Pinceau mélangeur")); // le chargement est un état de l'historique (PhotoCraft)
                emit toolOptionsChanged();
            }
            return;
        }
        tools_->mixerState.beginStroke(fgc);
        mixerSample_.reset();
        if (tools_->mixerSampleAll) {
            mixerSample_ = session_->visibleImage();
        }
        img::BrushSettings b = tools_->mixerBrush;
        b.seed = newStrokeSeed();
        const bool onMask = session_->grayTarget();
        mixer_.emplace(*destination, mixerSample_ ? &*mixerSample_ : nullptr, b, tools_->mixer, tools_->mixerState,
                       session_->doc().bounds(), session_->doc().selection(), !onMask && layer->transparencyLocked());
        strokeLabel_ = tr("Pinceau mélangeur");
        drag_ = Drag::Paint;
        session_->beginLiveFilterMask();
        // Une très grande forme prend trop de temps pour suivre la souris : son trait se peint au relâchement
        mixerWaits_ = b.size > kMixerPreviewSize;
        session_->notifyPixels(toQRect(mixerStep([x = static_cast<float>(docPos.x()), y = static_cast<float>(docPos.y()), p = static_cast<float>(pressure),
                                                  pose = pose_](img::MixerStroke& m) { return m.begin(x, y, p, pose); })));
        if (mixer_->holdsFirst()) showTail();
        if (b.buildUp) airTimer_.start();
        if (!tools_->mixerSymmetryWarned && activeSymmetry()) showSymmetryAlert();
        return;
    }
    const bool art = tools_->tool == Tool::ArtHistoryBrush && !eraserTip;
    strokeLabel_ = tools_->tool == Tool::AdjustmentBrush ? adjustmentLabel_
                   : art ? tr("Forme d'historique artistique")
                   : tools_->tool == Tool::HistoryBrush && !eraserTip ? tr("Forme d'historique")
                   : tools_->tool == Tool::PatternStamp && !eraserTip ? tr("Tampon de motif")
                   : strokeErases_ && !byKey ? tr("Gomme")
                                   : tr("Pinceau");
    // Forme d'historique, et gomme avec « Effacer de l'historique » (Alt l'inverse) : le pixel revient vers le même
    // calque (ou son masque) dans la source choisie dans le panneau Historique (par défaut l'instantané d'ouverture)
    std::optional<HistoryInk> ink;
    indexedSource_.reset();
    strokeFromHistory_ = !art && takesHistory(mods, eraserTip);
    if (art || takesHistory(mods, eraserTip)) {
        ink = historyInk(*layer, art, strokeErases_, false);
        if (!ink) return;
        indexedSource_ = ink->indexed;
        const img::Plane& snap = ink->snap;
        if (art) {
            img::ArtHistorySettings a = artSettings();
            a.seed = static_cast<uint32_t>(strokeSeed_ = static_cast<uint32_t>(newStrokeSeed())); // chaque appui a ses traits (PhotoCraft #31194)
            art_.emplace(*destination, snap, a, session_->doc().bounds(), session_->doc().selection(), !session_->grayTarget() && layer->transparencyLocked());
            drag_ = Drag::Paint;
            session_->beginLiveFilterMask();
            const img::ArtPoint press{static_cast<float>(docPos.x()), static_cast<float>(docPos.y()), static_cast<float>(pressure)};
            session_->notifyPixels(toQRect(art_->begin(press.x, press.y, press.pressure)));
            if (playedMs_) return; // l'enregistrement a déjà les départs de l'appui prolongé
            artHold_.emplace(press, static_cast<double>(strokeClock_.nsecsElapsed()) / 1e6, a.area, img::artSpacing(a.size, a.area, a.style));
            artTimer_.start();
            return;
        }
    }
    PaintPlan plan = strokePlan(*layer, *destination, docPos, eraserTip, ink ? ink->source : PixelReader{}, newStrokeSeed(), false, pressure);
    // La peinture s'arrête au bord de la toile ou, sur un calque déplacé qui en déborde, à celui de ses pixels (PhotoCraft #32204)
    img::Rect reach = session_->doc().bounds();
    if (destination == layer)
        if (const img::Rect tiles = layer->bounds(); tiles.united(reach) != reach) reach = reach.united(img::contentBounds(*layer));
    stroke_.emplace(*destination, plan.brush, plan.color, plan.erase, reach, session_->doc().selection());
    plan.dress(*stroke_);
    mirrorAxis_.reset();
    if (plan.symmetry && plan.symmetry->mode == img::SymmetryMode::Path) mirrorAxis_ = plan.symmetry;
    const bool buildUp = plan.brush.buildUp;
    if (!ink && destination == layer && (strokeErases_ || tools_->tool == Tool::Brush || tools_->tool == Tool::Pencil))
        session_->onJointAlpha([&] {
            // Sur la couche alpha, les couleurs sont noir et blanc quelles que soient celles du nuancier (PhotoCraft #28560)
            const QScopedValueRollback fore(tools_->foreground, QColor(Qt::black)), back(tools_->background, QColor(Qt::white));
            img::Plane& plane = *session_->paintTarget();
            const PaintPlan same = strokePlan(*layer, plane, docPos, eraserTip, {}, strokeSeed_, true, pressure);
            jointStrokes_.push_back({session_->alphaTarget(), {plane, same.brush, same.color, same.erase, session_->doc().bounds(), session_->doc().selection()}, {}});
            same.dress(jointStrokes_.back().stroke);
        });
    // Toutes les encres : le Pinceau, le Crayon et la Gomme les montrent en direct (PhotoCraft #27178)
    if (!ink && inkReplay_ && !session_->inkPass() && session_->allInks() && (strokeErases_ || tools_->tool == Tool::Brush || tools_->tool == Tool::Pencil)) {
        inkReplay_ = false;
        session_->otherInks([&] {
            img::Plane& plane = *session_->paintTarget();
            const PaintPlan same = strokePlan(*layer, plane, docPos, eraserTip, {}, strokeSeed_, true, pressure);
            jointStrokes_.push_back({session_->alphaTarget(), {plane, same.brush, same.color, same.erase, session_->doc().bounds(), session_->doc().selection()}, {}});
            same.dress(jointStrokes_.back().stroke);
        });
    }
    drag_ = Drag::Paint;
    session_->beginLiveFilterMask();
    session_->notifyPixels(toQRect(eachStroke([&](img::BrushStroke& s) { return s.begin(static_cast<float>(docPos.x()), static_cast<float>(docPos.y()), static_cast<float>(pressure), pose_); })));
    if (stroke_->holdsFirst()) showTail();
    if (buildUp) airTimer_.start();
}

namespace {
QString numberedLayerName(const img::Document& doc, const QString& base);
}

void CanvasWidget::commitFrame(const img::Path& outline)
{
    if (outline.empty()) return;
    // Un clic qui glisse de 3 pixels d'écran au plus ne fait pas de cadre (PhotoCraft #33942)
    if (const auto drawn = outline.controlBounds()) {
        const double screen = zoom_ * devicePixelRatioF();
        const auto side = [screen](double from, double to) { return std::round((std::round(to) - std::round(from)) * screen); };
        if (std::max(side((*drawn)[0], (*drawn)[2]), side((*drawn)[1], (*drawn)[3])) < 4) return;
    }
    const img::Document& d = session_->doc();
    // Le calque le plus haut sous sa forme devient l'image du cadre, quel que soit le calque actif (PhotoCraft #13860). Sans image
    // dessous, un calque de texte, de forme ou de remplissage actif la devient encore ; sinon le cadre est vide
    int content = -1;
    if (const auto cb = outline.controlBounds()) {
        const img::Rect box{static_cast<int>(std::floor((*cb)[0])), static_cast<int>(std::floor((*cb)[1])),
                            static_cast<int>(std::ceil((*cb)[2]) - std::floor((*cb)[0])), static_cast<int>(std::ceil((*cb)[3]) - std::floor((*cb)[1]))};
        content = img::frameContentUnder(d, box);
        const int a = d.activeOrNone();
        if (const img::Layer* l = content < 0 && a >= 0 ? &d.layer(a) : nullptr;
            l && (l->text || l->shape || l->fill) && d.shown(a) && !l->pixelsLocked() && img::frameOf(d, a) < 0 && img::frameTakesLayer(d, a, box))
            content = a;
    }
    const QString name = content >= 0 ? tr("Cadre %1").arg(QString::fromStdString(d.layer(content).name)) : numberedLayerName(d, tr("Cadre"));
    session_->makeFrame(outline, ToolState::shapeStroke(tools_->frame.s), name, content);
}

namespace {
// « base n » : le premier numéro libre parmi les calques (« Niveaux 1 », « Niveaux 2 »…), comme Photoshop
QString numberedLayerName(const img::Document& doc, const QString& base)
{
    int n = 1;
    for (const img::Layer& l : doc.layers()) {
        const QString name = QString::fromStdString(l.name);
        bool ok = false;
        if (name.startsWith(base + QLatin1Char(' '))) {
            const int v = name.mid(base.size() + 1).toInt(&ok);
            if (ok) n = std::max(n, v + 1);
        }
    }
    return QStringLiteral("%1 %2").arg(base).arg(n);
}
} // namespace

bool CanvasWidget::adjustmentBrushPrepare()
{
    auto& ab = tools_->adjustmentBrush;
    if (followAdjustmentLayer(*tools_, session_->doc().activeLayer(), session_->doc().color.format)) emit toolOptionsChanged();
    const auto& entries = adjustmentBrushEntries();
    // Un choix grisé dans ce mode reste le choix : le trait prend la première entrée proposée (PhotoCraft, offered_kind)
    const int used = adjustmentBrushEntryIn(ab.entry, session_->doc().color.format);
    if (used < 0 || used >= static_cast<int>(entries.size()) || !entries[static_cast<size_t>(used)].kind) return false;
    const AdjustmentBrushEntry& e = entries[static_cast<size_t>(used)];
    const img::Layer* active = session_->doc().activeLayer();
    if (adjustmentBrushNeedsMask(e, active)) {
        emit message(tr("Le calque de réglage actif n'a pas de masque de fusion à peindre. Ajoutez-en un d'abord."));
        return false;
    }
    if (!adjustmentBrushPaints(e, active)) ab.ownColor = false;
    const bool subtract = ab.subtract, ownColor = ab.ownColor;
    ab.brush.mode = img::BlendMode::Normal;
    // Un masque dynamique ne se peint pas : le trait fait son propre calque
    if (adjustmentBrushPaints(e, active) && !session_->chosenMask()->dynamic) {
        session_->setEditingMask(true);
        adjustmentLabel_ = tr("Pinceau de réglage");
    } else {
        const QString base = QCoreApplication::translate("Tools", e.label);
        img::Adjustment made = adjustmentBrushLayer(e, session_->doc().color.format);
        if (const int grain = takePreviewGrain(); grain && made.kind == img::Adjustment::Kind::Grain) made.grainSeed = grain; // le grain qu'on voyait sous la pointe
        session_->newAdjustmentBrushLayer(made, numberedLayerName(session_->doc(), base), base);
        adjustmentLabel_ = tr("Nouveau calque de réglage");
    }
    ab.followed = session_->doc().activeLayer() ? session_->doc().activeLayer()->uid : 0;
    // Ajouter peint en blanc sur noir, Soustraire en noir sur blanc (couleurs de l'outil, comme Photoshop) ; une autre couleur
    // choisie sur le masque du calque peint son gris et reste (PhotoCraft #31172). Le masque est la cible à présent : ce sont
    // ses couleurs qui changent, pas celles de l'image
    ab.subtract = subtract;
    ab.ownColor = ownColor;
    if (!ownColor) {
        tools_->foreground = subtract ? QColor(Qt::black) : QColor(Qt::white);
        tools_->background = subtract ? QColor(Qt::white) : QColor(Qt::black);
        emit toolColorsChanged();
    }
    return true;
}

bool CanvasWidget::addAdjustmentBrushLayer(int entry)
{
    const auto& entries = adjustmentBrushEntries();
    const img::PixelFormat format = session_->doc().color.format;
    if (entry < 0 || entry >= static_cast<int>(entries.size()) || format.mode == img::ColorMode::Indexed) return false;
    const AdjustmentBrushEntry& e = entries[static_cast<size_t>(entry)];
    if (!e.kind || !adjustmentBrushOffered(e, format)) return false;
    auto& ab = tools_->adjustmentBrush;
    // Le masque devient la cible ; les couleurs et le sens choisis restent ceux du prochain trait
    const auto kept = std::tuple(tools_->foreground, tools_->background, ab.subtract, ab.ownColor);
    const QString base = QCoreApplication::translate("Tools", e.label);
    session_->newAdjustmentBrushLayer(adjustmentBrushLayer(e, format), numberedLayerName(session_->doc(), base), base, true);
    ab.entry = entry;
    ab.followed = session_->doc().activeLayer()->uid;
    std::tie(tools_->foreground, tools_->background, ab.subtract, ab.ownColor) = kept;
    emit toolColorsChanged();
    emit toolOptionsChanged();
    return true;
}

void CanvasWidget::finishAdjustObject()
{
    auto& ab = tools_->adjustmentBrush;
    if (followAdjustmentLayer(*tools_, session_->doc().activeLayer(), session_->doc().color.format)) emit toolOptionsChanged();
    const auto& entries = adjustmentBrushEntries();
    const int used = adjustmentBrushEntryIn(ab.entry, session_->doc().color.format);
    if (used < 0 || used >= static_cast<int>(entries.size()) || !entries[static_cast<size_t>(used)].kind) return;
    const AdjustmentBrushEntry& e = entries[static_cast<size_t>(used)];
    // Un clic (moins de 2 pixels dans un sens) cherche l'objet sous le point, un rectangle celui qu'il contient
    const QRectF r = QRectF(objStart_, objEnd_).normalized();
    const bool rect = r.width() >= 2 && r.height() >= 2;
    const QRect box(QPoint(static_cast<int>(std::floor(r.left())), static_cast<int>(std::floor(r.top()))),
                    QPoint(static_cast<int>(std::ceil(r.right())) - 1, static_cast<int>(std::ceil(r.bottom())) - 1));
    const img::Layer* active = session_->doc().activeLayer();
    if (adjustmentBrushNeedsMask(e, active)) {
        emit message(tr("Le calque de réglage actif n'a pas de masque de fusion à peindre. Ajoutez-en un d'abord."));
        return;
    }
    const bool into = adjustmentBrushPaints(e, active) && !session_->chosenMask()->dynamic;
    const QString base = QCoreApplication::translate("Tools", e.label);
    const bool subtract = ab.subtract;
    const bool found = session_->adjustmentBrushObject(rect ? std::nullopt : std::optional<QPointF>(objEnd_), box, adjustmentBrushLayer(e, session_->doc().color.format),
                                                       numberedLayerName(session_->doc(), base), into, ab.subtract, rect ? nullptr : cachedObject(objEnd_).get());
    if (found) {
        // Un objet appliqué : le bouton revient (il ne sert qu'une fois), le masque est ciblé avec les couleurs du trait
        ab.chooseObject = false;
        ab.subtract = subtract;
        tools_->foreground = subtract ? QColor(Qt::black) : QColor(Qt::white);
        tools_->background = subtract ? QColor(Qt::white) : QColor(Qt::black);
        ab.followed = session_->doc().activeLayer() ? session_->doc().activeLayer()->uid : 0;
        emit toolColorsChanged();
        emit toolOptionsChanged();
    } else if (rect) {
        emit message(tr("Impossible de trouver un objet à sélectionner. Le contraste des bords est peut-être insuffisant, ou l'objet est trop petit."));
    }
}

// ---------------------------------------------------------------- outil Retirer

// Des traits attendent-ils encore ? Ils sont abandonnés si l'outil, le calque ou la cible a changé
bool CanvasWidget::removeLive()
{
    if (removeWaiting_.empty()) return false;
    const img::Layer* layer = session_->doc().activeLayer();
    if (tools_->tool == Tool::Remove && (layer ? layer->uid : 0) == removeLayer_ && session_->paintTarget() == removePlane_) return true;
    cancelRemove();
    return false;
}

void CanvasWidget::removeChanged()
{
    emit removeWaitingChanged(removeWaiting());
    if (!removeWaiting_.empty()) emit message(tr("Traits à supprimer : %1 (Entrée applique, Échap annule)").arg(removeWaiting()));
    update();
}

void CanvasWidget::removeFinish(bool alt)
{
    img::RemoveArea area{std::move(heal_->mask), tools_->remove.subtract || alt};
    heal_.reset();
    update();
    if (area.subtract && removeWaiting_.empty()) {
        if (tools_->remove.afterEach)
            emit message(tr("Aucune zone peinte à soustraire. Décochez d'abord « Supprimer après chaque trait » pour en peindre une."));
        return;
    }
    if (tools_->remove.afterEach && !area.subtract) {
        const Session::Later later(session_);
        QApplication::setOverrideCursor(Qt::WaitCursor);
        session_->removeStrokes({std::move(area)}, tools_->remove);
        QApplication::restoreOverrideCursor();
        return;
    }
    const img::Layer* layer = session_->doc().activeLayer();
    removeLayer_ = layer ? layer->uid : 0; // une couche alpha peut être ciblée sans calque actif
    removePlane_ = session_->paintTarget();
    if (!removePlane_) return;
    removeWaiting_.push_back(std::move(area));
    removeChanged();
}

bool CanvasWidget::commitRemove()
{
    if (!removeLive()) return false;
    const std::vector<img::RemoveArea> strokes = std::move(removeWaiting_);
    removeWaiting_.clear();
    removeChanged();
    {
        const Session::Later later(session_);
        QApplication::setOverrideCursor(Qt::WaitCursor);
        session_->removeStrokes(strokes, tools_->remove);
        QApplication::restoreOverrideCursor();
    }
    // Abandonné en route : les traits attendent de nouveau, removeLive dit s'ils valent encore
    if (session_->isWholeLate())
        connect(session_, &Session::wholeEnded, this, [this, strokes, was = session_->history().stateId(session_->history().index())] {
            session_->finishLate();
            if (session_->history().stateId(session_->history().index()) != was || !removeWaiting_.empty()) return;
            removeWaiting_ = strokes;
            if (removeLive()) removeChanged();
        }, static_cast<Qt::ConnectionType>(Qt::QueuedConnection | Qt::SingleShotConnection));
    return true;
}

bool CanvasWidget::cancelRemove()
{
    if (removeWaiting_.empty()) return false;
    removeWaiting_.clear();
    removeChanged();
    return true;
}

bool CanvasWidget::undoRemove()
{
    if (!removeLive()) return false;
    removeWaiting_.pop_back();
    removeChanged();
    return true;
}

// Incrustation : les traits en attente et celui en cours, moins les traits soustraits
void CanvasWidget::paintRemove(QPainter& p)
{
    if (tools_->tool != Tool::Remove) return;
    std::vector<std::pair<const img::Plane*, bool>> planes;
    for (const img::RemoveArea& a : removeWaiting_) planes.emplace_back(&a.mask, a.subtract);
    const bool live = heal_ && heal_->remove;
    if (live && !(tools_->remove.subtract || (mods_ & Qt::AltModifier))) planes.emplace_back(&heal_->mask, false);
    img::Rect area;
    for (const auto& [plane, subtract] : planes)
        if (!subtract) area = area.united(plane->bounds().intersected(session_->doc().bounds()));
    const QRect seen = QRectF(toDoc(QPointF(0, 0)), toDoc(QPointF(width(), height()))).normalized().toAlignedRect();
    if (!viewTransformed()) area = area.intersected({seen.x(), seen.y(), seen.width(), seen.height()});
    if (area.empty()) return;
    QImage tint(area.w, area.h, QImage::Format_RGBA8888_Premultiplied);
    tint.fill(Qt::transparent);
    QPainter t(&tint);
    QImage one(area.w, area.h, QImage::Format_RGBA8888_Premultiplied);
    std::stable_sort(planes.begin(), planes.end(), [](const auto& a, const auto& b) { return a.second < b.second; }); // les soustraits à la fin
    for (const auto& [plane, subtract] : planes) {
        plane->pixels.readRect(area.translated(-plane->x, -plane->y), one.bits(), one.bytesPerLine());
        t.setCompositionMode(subtract ? QPainter::CompositionMode_DestinationOut : QPainter::CompositionMode_SourceOver);
        t.drawImage(0, 0, one);
    }
    t.setCompositionMode(QPainter::CompositionMode_SourceIn);
    t.fillRect(tint.rect(), tools_->remove.overlay);
    t.end();
    p.save();
    p.setOpacity(tools_->remove.overlayOpacity / 100.0);
    p.drawImage(QRectF(fromDoc({static_cast<double>(area.x), static_cast<double>(area.y)}), QSizeF(area.w, area.h) * zoom_), tint);
    p.restore();
}

// Lissage du trait : celui de la forme de l'outil, même quand la barre d'options ne le montre pas (retouche, historique,
// Retirer… : 10 % au départ pour la plupart). Aucun pour les tampons de clonage et correcteurs, le Remplacement de couleur, la
// Gomme d'arrière-plan et la gomme en mode Pavé (règles de PhotoCraft), ni pour une ligne tracée avec Maj.
img::SmoothingSettings CanvasWidget::strokeSmoothing() const
{
    const img::SmoothingSettings none{.enabled = false, .amount = 0};
    if (lineStroke_ || art_) return none;
    switch (tools_->tool) {
    case Tool::Eraser: return tools_->eraserMode == EraserMode::Block ? none : tools_->eraser.smoothing;
    case Tool::CloneStamp:
    case Tool::Healing:
    case Tool::SpotHealing:
    case Tool::ColorReplacement:
    case Tool::BackgroundEraser: return none;
    default: return tools_->activeBrush().smoothing;
    }
}

// Le lissage suit-il le temps ? Sinon (retouche, tampon de motif, mélangeur…) il suit la longueur du chemin, et le pinceau
// ne rattrape pas un pointeur immobile (PhotoCraft, parse_brush_timed)
bool CanvasWidget::strokeTimed() const
{
    const Tool t = tools_->tool;
    return pacedStroke() || t == Tool::Brush || t == Tool::Pencil || t == Tool::Eraser || t == Tool::AdjustmentBrush ||
           ((t == Tool::Dodge || t == Tool::Burn || t == Tool::HistoryBrush) && tools_->activeBrush().buildUp);
}

// Case Pas décochée : les tampons suivent le temps (img::SpeedSpacing)
bool CanvasWidget::pacedStroke() const
{
    const Tool t = tools_->tool;
    return (t == Tool::Brush || t == Tool::Pencil || t == Tool::Eraser || t == Tool::Smudge) && !tools_->activeBrush().spacingEnabled;
}

img::PenPose CanvasWidget::pacedPose(const img::SmoothPoint& q) const
{
    img::PenPose pose = q.pose;
    pose.ms = pacedStroke() ? q.time : 0;
    return pose;
}

// Crayon : un point à portée d'un repère s'y pose, sur le pixel d'après, ou le dernier du canevas quand le repère est à son
// bord. Les repères seuls, et le Crayon seul (PhotoCraft #33047).
QPointF CanvasWidget::pencilGuides(QPointF d) const
{
    if (tools_->tool != Tool::Pencil) return d;
    const float size = tools_->pencil.size;
    const auto placed = [&](double v, bool vertical, double across, double far) {
        const auto guide = snapValue(v, vertical, SnapGuides, {{across, across}});
        return guide ? double(img::pencilCenter(*guide == far ? *guide - 0.5 : *guide, size)) : v;
    };
    return {placed(d.x(), true, d.y(), session_->doc().width()), placed(d.y(), false, d.x(), session_->doc().height())};
}

QPointF CanvasWidget::constrainStroke(QPointF p, bool shift)
{
    if (!shift) {
        strokeAxis_.reset();
        return p;
    }
    if (!strokeAxis_) strokeAxis_ = StrokeAxis{strokeLast_, std::nullopt, strokePlaced_};
    const QPointF o = strokeAxis_->origin, d = p - o;
    if (!strokeAxis_->dir) {
        if (std::hypot(d.x(), d.y()) < 3 / zoom_) return o;
        const Tool t = tools_->tool;
        if (t == Tool::Brush || t == Tool::Eraser || t == Tool::BackgroundEraser) {
            // Horizontale ou verticale ; une diagonale exacte ne choisit pas encore
            if (std::abs(std::abs(d.x()) - std::abs(d.y())) <= 0.001 / zoom_) return o;
            strokeAxis_->dir = std::abs(d.x()) > std::abs(d.y()) ? QPointF(1, 0) : QPointF(0, 1);
        } else {
            const double a = std::round(std::atan2(d.y(), d.x()) / (M_PI / 4)) * (M_PI / 4);
            strokeAxis_->dir = QPointF(std::cos(a), std::sin(a));
        }
    }
    return o + *strokeAxis_->dir * QPointF::dotProduct(d, *strokeAxis_->dir);
}

void CanvasWidget::showPaintChange(img::Rect changed)
{
    if (!heal_ || heal_->spot || heal_->remove) return session_->notifyPixels(toQRect(changed));
    if (changed.empty()) return;
    heal_->pending = heal_->pending.united(changed);
    if (!healPreview_.isActive()) healPreview_.start();
}

img::Rect CanvasWidget::applyHealing(img::Plane& target, img::Rect clip, int previewCells)
{
    const HealSettings& h = tools_->heal;
    const auto* layer = session_->doc().activeLayer();
    const bool keepAlpha = layer && !session_->grayTarget() && layer->transparencyLocked();
    const auto mode = usableMode(h.brush.mode, session_->targetHasTransparency(), !session_->grayTarget());
    if (patternPreview_) // pendant le trait aussi, d'un seul tenant par-delà le bord
        return img::healStrokeWrapped(target, heal_->before, heal_->mask, heal_->source, mode, h.replace, keepAlpha, session_->doc().bounds(), clip, previewCells);
    return img::healStroke(target, heal_->before, heal_->mask, heal_->source, mode, h.replace, keepAlpha, clip, previewCells);
}

void CanvasWidget::previewHealing()
{
    if (!heal_ || heal_->spot || heal_->remove || drag_ != Drag::Paint) return;
    img::Plane* target = session_->paintTarget();
    if (!target || heal_->pending.empty()) return;
    // Regrouper les événements d’une trame. Sur un long trait, ne recalculer que les nouveaux
    // tampons et leur voisinage. La grille réduite ne sert qu’au raccord de lumière.
    const auto r = heal_->pending;
    heal_->pending = {};
    const int pad = std::clamp(int(tools_->heal.brush.size), 16, 128);
    const auto clip = img::Rect{r.x - pad, r.y - pad, r.w + 2 * pad, r.h + 2 * pad}.intersected(session_->doc().bounds());
    const auto changed = applyHealing(*target, clip, 4096);
    heal_->previewed = heal_->previewed.united(changed);
    if (!changed.empty()) session_->notifyPixels(toQRect(changed));
}

bool CanvasWidget::healsApart() const
{
    // Une petite réparation ne se sent pas ; une action enregistrée ou jouée attend chaque étape
    constexpr double kSmall = 128 * 128;
    if (session_->healing() || !heal_->sourceOf) return heal_->sourceOf != nullptr;
    const double size = heal_->spot ? tools_->spotHeal.brush.size : tools_->heal.brush.size;
    const QSizeF reach(heal_->high.x() - heal_->low.x() + size, heal_->high.y() - heal_->low.y() + size);
    return reach.width() * reach.height() > kSmall && !session_->grayTarget() && !recorder::on() && !playedMs_;
}

bool CanvasWidget::healChains(const QEvent* e) const
{
    const Tool t = tools_->tool;
    if (drag_ != Drag::None || spaceDown_ || session_->grayTarget() || recorder::on() || static_cast<const QSinglePointEvent*>(e)->button() != Qt::LeftButton ||
        (static_cast<const QInputEvent*>(e)->modifiers() & ~Qt::KeypadModifier))
        return false;
    if (e->type() == QEvent::TabletPress && static_cast<const QTabletEvent*>(e)->pointerType() == QPointingDevice::PointerType::Eraser) return false;
    if (t == Tool::SpotHealing) return !tools_->spotHeal.allLayers;
    // La source prise dans l'image composée dépend du trait qui se répare
    return t == Tool::Healing && (tools_->heal.usePattern || tools_->heal.sample == CloneSample::Current || tools_->clone.slot().owner != session_);
}

void CanvasWidget::finishPaint(bool commit)
{
    const auto freed = qScopeGuard([this] { session_->holdHeals(false); });
    diagnostics::record("paint.finish", session_, tools_);
    strokeUndo_.reset();
    const auto endPaint = qScopeGuard([this] { diagnostics::record("paint.end", session_, tools_); });
    dropTail();
    if (smoother_) {
        // Rattrapage à la fin du trait, et dernier arc
        std::vector<img::SmoothPoint> out;
        smoother_->finish(out);
        for (const img::SmoothPoint& q : out) paintSegment(static_cast<float>(q.x), static_cast<float>(q.y), q.pressure, pacedPose(q));
        if (mirrorSmoother_) {
            out.clear();
            mirrorSmoother_->finish(out);
            paintMirror(out);
        }
        smoother_.reset();
        mirrorSmoother_.reset();
        smoothTimer_.stop();
        update();
    }
    airTimer_.stop();
    if (mixer_) {
        mixerWaits_ = false;
        img::Rect late;
        for (const auto& step : std::exchange(mixerLate_, {}))
            late = late.united(step(*mixer_));
        late = late.united(mixer_->finish());
        if (!late.empty()) session_->notifyPixels(toQRect(late));
        mixer_.reset();
        mixerSample_.reset();
        tools_->mixerState.endStroke(session_->mixerColor(toToolColor(tools_->foreground)), tools_->mixer.cleanAfterStroke, tools_->mixer.loadAfterStroke);
        emit toolOptionsChanged();
    }
    if (art_ && artHold_ && commit) artHold(artHold_->last());
    artTimer_.stop();
    artHold_.reset();
    art_.reset();
    if (stroke_) showPaintChange(eachStroke([](img::BrushStroke& s) { return s.finish(); }));
    if (const auto from = std::exchange(indexedSource_, nullptr); from && stroke_ && commit) {
        img::Document& doc = session_->doc();
        const img::Layer* layer = doc.activeLayer();
        if (const img::Layer* before = layer ? session_->history().currentLayer(layer->uid) : nullptr)
            img::recordPaintedIndices(doc.color, doc.bounds(), *layer, *before, *from, [this](int x, int y) { return stroke_->covered(x, y) > 0; }, stroke_->touched());
    }
    healPreview_.stop();
    stroke_.reset();
    jointStrokes_.clear();
    retouch_.reset();
    if (heal_ && heal_->remove) {
        removeFinish(mods_ & Qt::AltModifier);
        return;
    }
    if (heal_) {
        heal_->coverage.reset();
        img::Plane* target = session_->paintTarget();
        if (!target) {
            heal_.reset();
            cloneOffset_.reset();
            return;
        }
        const img::Layer* layer = session_->doc().activeLayer();
        const bool keepAlpha = layer && !session_->grayTarget() && layer->transparencyLocked();
        const img::Rect bounds = session_->doc().bounds();
        // Tout ce qu'il faut pour réparer le calque d'avant le trait, dans ce fil ou un autre
        std::function<void(img::Plane&, const img::PixelSource&)> repair;
        img::Rect area = heal_->mask.bounds().intersected(bounds);
        if (heal_->spot) {
            const SpotHealSettings& sh = tools_->spotHeal;
            const img::BlendMode mode = usableMode(sh.brush.mode, session_->targetHasTransparency(), !session_->grayTarget());
            repair = [mask = heal_->mask, type = sh.type, size = sh.brush.size, mode, replace = sh.replace, keepAlpha, bounds, one = heal_->singlePoint](img::Plane& p, const img::PixelSource& source) {
                const img::Plane before = p;
                img::spotHeal(p, before, mask, source, type, size, mode, replace, keepAlpha, bounds, one);
            };
        } else {
            const HealSettings& h = tools_->heal;
            const img::BlendMode mode = usableMode(h.brush.mode, session_->targetHasTransparency(), !session_->grayTarget());
            repair = [mask = heal_->mask, mode, replace = h.replace, keepAlpha, bounds, wrap = patternPreview_](img::Plane& p, const img::PixelSource& source) {
                const img::Plane before = p;
                if (wrap) return static_cast<void>(img::healStrokeWrapped(p, before, mask, source, mode, replace, keepAlpha, bounds, bounds));
                img::healStroke(p, before, mask, source, mode, replace, keepAlpha, bounds, 0);
            };
            area = area.united(heal_->previewed);
        }
        if (commit && healsApart() && !session_->allInks()) {
            // L'aperçu reste à l'écran jusqu'au résultat, et le trait suivant n'attend pas
            session_->healChains = [this](QObject* watched, QEvent* e) { return watched == this && healChains(e); };
            session_->startHeal(std::move(heal_->before), {strokeLabel_, area, [repair, sourceOf = heal_->sourceOf](img::Plane& p) { repair(p, sourceOf(p)); }});
            heal_.reset();
            if (cloneOffset_) update();
            cloneOffset_.reset();
            recordTape();
            return;
        }
        if (session_->healing()) { // celui-ci suit leur résultat
            session_->finishLate();
            heal_->before = *target;
            if (heal_->sourceOf) heal_->source = heal_->sourceOf(heal_->before);
        }
        // Le raccord définitif repart intégralement des pixels d'origine, valeurs exactes comprises.
        target->pixels = heal_->before.pixels;
        repair(*target, heal_->source);
        session_->notifyPixels(toQRect(area));
        heal_.reset();
    }
    if (cloneOffset_) update();
    cloneOffset_.reset();
    if (commit && std::exchange(inkReplay_, false)) {
        const QString label = strokeLabel_;
        replayOnInks();
        strokeLabel_ = label;
    }
    if (commit) {
        // Une action enregistrée ou jouée attend chaque étape
        if (recorder::on() || playedMs_) session_->commit(strokeLabel_, img::History::Change::PixelEdit);
        else session_->commitStroke(strokeLabel_);
        if ((tools_->tool == Tool::Brush || tools_->tool == Tool::HistoryBrush) && !strokeErases_ && !playedMs_) noteBrushEnd();
        recordTape();
    } else {
        session_->endLiveFilterMask();
    }
    settleSymmetryAlert();
}

void CanvasWidget::settleSymmetryAlert()
{
    if (auto* box = symmetryAlert_.data()) {
        symmetryAlert_.clear();
        // La souris ou le stylet a fini son trait. La boîte peut maintenant prendre le focus.
        box->hide();
        box->setWindowFlags(box->windowFlags() & ~(Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus));
        box->setAttribute(Qt::WA_ShowWithoutActivating, false);
        box->open();
    }
}

img::Rect CanvasWidget::paintStep(float x, float y, float p, const img::PenPose& pose)
{
    const img::Rect changed = mixer_ ? mixerStep([=](img::MixerStroke& m) { return m.lineTo(x, y, p, pose); }) : art_ ? art_->add(x, y, p) : retouch_ ? retouch_->lineTo(x, y, p, pose) : eachStroke([&](img::BrushStroke& s) { return s.lineTo(x, y, p, pose); });
    if (heal_) {
        heal_->low = {std::min<double>(heal_->low.x(), x), std::min<double>(heal_->low.y(), y)};
        heal_->high = {std::max<double>(heal_->high.x(), x), std::max<double>(heal_->high.y(), y)};
    }
    if (heal_ && heal_->coverage) {
        heal_->singlePoint = false;
        heal_->coverage->lineTo(x, y, p, pose);
    }
    return changed;
}

void CanvasWidget::dropTail()
{
    if (!underTail_) return;
    if (img::Plane* target = session_->paintTarget()) target->pixels = std::move(*underTail_);
    for (JointStroke& j : jointStrokes_)
        if (j.underTail) session_->doc().channels[static_cast<size_t>(j.channel)].plane.pixels = *std::exchange(j.underTail, std::nullopt);
    underTail_.reset();
    session_->notifyPixels(toQRect(std::exchange(tail_, {})));
}

// Un pas du Pinceau mélangeur, ou sa mise en attente jusqu'au relâchement
img::Rect CanvasWidget::mixerStep(std::function<img::Rect(img::MixerStroke&)> step)
{
    if (!mixerWaits_) return step(*mixer_);
    mixerLate_.push_back(std::move(step));
    return {};
}

void CanvasWidget::showTail()
{
    tailTimer_.stop();
    dropTail();
    // La Densité, la Goutte d'eau et les autres retouches n'en montrent pas, comme dans PhotoCraft
    const bool held = stroke_ ? stroke_->holdsFirst() : mixer_ && mixer_->holdsFirst(); // le premier tampon attend sa direction
    if ((!stroke_ && !mixer_) || (!smoother_ && !held) || retouch_ || art_ || heal_ || mixerWaits_) return;
    img::Plane* target = session_->paintTarget();
    if (!target) return;
    std::vector<img::SmoothPoint> out;
    if (smoother_) {
        img::StrokeSmoother rest = *smoother_;
        rest.finish(out);
    }
    std::vector<img::SmoothPoint> mirrored;
    if (mirrorSmoother_) {
        img::StrokeSmoother other = *mirrorSmoother_;
        other.finish(mirrored);
    }
    if (out.empty() && mirrored.empty() && !held) return;
    underTail_ = target->pixels;
    if (mixer_) {
        // Pinceau mélangeur : la fin se peint sur une copie du trait, et la charge de la forme, que la copie partage avec
        // lui, revient à ce qu'elle était. Rien de la fin n'entre dans le pas suivant (PhotoCraft, LiveMixer::push).
        const img::MixerState load = tools_->mixerState;
        img::MixerStroke copy = *mixer_;
        for (const img::SmoothPoint& q : out) tail_ = tail_.united(copy.lineTo(static_cast<float>(q.x), static_cast<float>(q.y), q.pressure, pacedPose(q)));
        tail_ = tail_.united(copy.finish());
        tools_->mixerState = load;
    } else {
        const auto follow = [&](img::BrushStroke copy) {
            for (const img::SmoothPoint& q : out) tail_ = tail_.united(copy.lineTo(static_cast<float>(q.x), static_cast<float>(q.y), q.pressure, pacedPose(q)));
            for (const img::SmoothPoint& q : mirrored) tail_ = tail_.united(copy.mirrorTo(static_cast<float>(q.x), static_cast<float>(q.y), q.pressure, pacedPose(q)));
            tail_ = tail_.united(copy.finish());
        };
        follow(*stroke_);
        for (JointStroke& j : jointStrokes_) {
            j.underTail = session_->doc().channels[static_cast<size_t>(j.channel)].plane.pixels;
            follow(j.stroke);
        }
    }
    if (tail_.empty()) {
        underTail_.reset();
        for (JointStroke& j : jointStrokes_) j.underTail.reset();
    }
    else session_->notifyPixels(toQRect(tail_));
    tailClock_.start();
}

void CanvasWidget::artHold(img::ArtPoint at)
{
    std::vector<img::ArtPoint> path;
    artHold_->advance(at, static_cast<double>(strokeClock_.nsecsElapsed()) / 1e6, path);
    img::Rect changed;
    for (const img::ArtPoint& q : path) {
        changed = changed.united(art_->add(q.x, q.y, q.pressure));
        if (tape_) tape_->push_back({QPointF(q.x, q.y), q.pressure, pose_, strokeMs(), 0}); // les points du trait, comme PhotoCraft
    }
    if (!changed.empty()) session_->notifyPixels(toQRect(changed));
}

quint64 CanvasWidget::newStrokeSeed()
{
    if (playedSeed_) return strokeSeed_ = *playedSeed_;
    return strokeSeed_ = previewSeed(true); // celle de l'aperçu qu'on voyait
}

void CanvasWidget::holdAirbrush(double ms)
{
    dropTail();
    if (stroke_) showPaintChange(eachStroke([ms](img::BrushStroke& s) { return s.advanceTime(ms); }));
    else if (mixer_) showPaintChange(mixerStep([ms](img::MixerStroke& m) { return m.advanceTime(ms); }));
    else if (retouch_) showPaintChange(retouch_->advanceTime(ms));
}

void CanvasWidget::paintSegment(float x, float y, float p, const img::PenPose& pose)
{
    if (art_ && artHold_) {
        artHold({x, y, p});
        strokeEnd_ = StrokePoint{QPointF(x, y), p, pose.tiltX, pose.tiltY};
        return;
    }
    dropTail();
    // Case Pas décochée : le trait garde le temps de chaque point, et zéro au bout d'une ligne ; rejoué, il pose les mêmes tampons
    const double ms = !pacedStroke() || playedMs_ ? strokeMs() : pose.ms;
    img::PenPose at = pose;
    at.ms = pacedStroke() ? ms : 0;
    if (tape_) tape_->push_back({QPointF(x, y), p, at, ms, ms});
    showPaintChange(paintStep(x, y, p, at));
    if (stroke_ && !mixer_ && !art_ && !retouch_ && stroke_->settings().buildUp) {
        showPaintChange(eachStroke([ms](img::BrushStroke& s) { return s.advanceTime(ms); }));
        if (!airTimer_.isActive() && !playedMs_) airTimer_.start();
    }
    if (retouch_) session_->notifyPixels(toQRect(retouch_->advanceTime(ms)));
    if (mixer_) session_->notifyPixels(toQRect(mixerStep([ms](img::MixerStroke& m) { return m.advanceTime(ms); })));
    if (heal_ && heal_->remove) update(); // l'incrustation grandit avec le trait
    strokeEnd_ = StrokePoint{QPointF(x, y), p, pose.tiltX, pose.tiltY};
    if (cloneOffset_) update();
}

// La copie du trait d'après un tracé, par des points déjà reflétés et lissés
void CanvasWidget::paintMirror(const std::vector<img::SmoothPoint>& points)
{
    if (!stroke_ || points.empty()) return;
    dropTail();
    for (const img::SmoothPoint& q : points) showPaintChange(eachStroke([&](img::BrushStroke& s) { return s.mirrorTo(static_cast<float>(q.x), static_cast<float>(q.y), q.pressure, pacedPose(q)); }));
}

void CanvasWidget::paintThrough(const img::SmoothPoint& point)
{
    const img::SmoothingSettings cfg = strokeSmoothing();
    if (!cfg.enabled) {
        paintSegment(static_cast<float>(point.x), static_cast<float>(point.y), point.pressure, pacedPose(point));
        return;
    }
    std::vector<img::SmoothPoint> out;
    // D'après un tracé, les points du pointeur se reflètent avant le lissage, comme dans PhotoCraft : la copie a le sien
    const auto reflected = [this](img::SmoothPoint q) {
        if (const std::optional<img::Mirror> m = mirrorAxis_->localMirror(q.x, q.y)) {
            const auto at = m->map(q.x, q.y);
            q.x = at[0];
            q.y = at[1];
        }
        return q;
    };
    if (!smoother_) {
        smoother_.emplace(cfg, zoom_);
        smoother_->push(smoothStart_, out); // le point du clic, déjà peint
        out.clear();
        mirrorSmoother_.reset();
        if (stroke_ && mirrorAxis_) {
            mirrorSmoother_.emplace(cfg, zoom_);
            mirrorSmoother_->push(reflected(smoothStart_), out);
            out.clear();
            stroke_->setMirrorApart(true);
            for (JointStroke& j : jointStrokes_) j.stroke.setMirrorApart(true);
        }
    }
    img::SmoothPoint p = point;
    if (!strokeTimed()) p.time = 0;
    const bool settled = !smoother_->waiting(); // après une pause, le point ne trace rien mais ouvre un arc en attente
    smoother_->push(p, out);
    for (const img::SmoothPoint& q : out) paintSegment(static_cast<float>(q.x), static_cast<float>(q.y), q.pressure, pacedPose(q));
    if (mirrorSmoother_) {
        std::vector<img::SmoothPoint> other;
        mirrorSmoother_->push(reflected(p), other);
        paintMirror(other);
    }
    // Entre deux pas, la fin ne suit le pointeur qu'avec « Rattraper en fin de trait » : inutile de la refaire à 1000 Hz
    if (!out.empty() || (settled && smoother_->waiting()) || (cfg.catchUpOnEnd && (!tailClock_.isValid() || tailClock_.elapsed() >= 8))) showTail();
    else if (cfg.catchUpOnEnd && !tailTimer_.isActive()) tailTimer_.start(static_cast<int>(std::max<qint64>(1, 8 - tailClock_.elapsed())));
    // Le pointeur peut s'arrêter : le pinceau continue de le rattraper
    if (smoother_->waiting() && !smoothTimer_.isActive()) smoothTimer_.start();
    if (cfg.pulledString || smoother_->smoother().string()) update(); // la corde suit le pointeur
}

// Heure du mouvement dans le trait, en nanosecondes : celle où la souris a bougé. Plusieurs mouvements reçus d'un coup
// après une image lente gardent ainsi leur écart, et le lissage fait autant de pas que s'il les avait suivis en direct.
qint64 CanvasWidget::moveTime()
{
    const qint64 now = strokeClock_.nsecsElapsed();
    if (!eventStamp_) return now;
    const qint64 offset = now / 1'000'000 - static_cast<qint64>(eventStamp_);
    stampOffset_ = std::min(stampOffset_.value_or(offset), offset);
    const qint64 at = (static_cast<qint64>(eventStamp_) + *stampOffset_) * 1'000'000;
    // Une horloge différente de la nôtre ne compte pas
    return now - at > 250'000'000 ? now : std::clamp(at, std::min(moveNs_, now), now);
}

void CanvasWidget::pointerMove(QPointF pos, double pressure, Qt::KeyboardModifiers mods)
{
    if (magnetic_ && bool(mods_ & Qt::AltModifier) != bool(mods & Qt::AltModifier)) magnetic_->altChanged(mods & Qt::AltModifier);
    mods_ = mods;
    holdShift(mods & Qt::ShiftModifier);
    holdAlt(mods & Qt::AltModifier);
    if (drag_ == Drag::EditBox) {
        editBox_ = editBoxDragged(editFrom_, editPart_, toDoc(pos) - editStart_);
        update();
        return;
    }
    if (editBox_ && drag_ == Drag::None) {
        // Gauche, droite, haut, bas, puis les coins
        static constexpr QPointF directions[] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
        const int part = editBoxPart(*editBox_, toDoc(pos), kEditBoxReach / zoom_);
        setCursor(part == 0 ? Qt::ArrowCursor : part == 1 ? Qt::SizeAllCursor : resizeShape(directions[part - 2]));
        lastPos_ = pos;
        return;
    }
    if (drag_ == Drag::MoveControl) {
        if (pos == lastPos_) return;
        // Un calque verrouillé : une seule alerte, et le geste s'arrête là
        const QPointF from = lastPos_;
        const Qt::KeyboardModifiers pressed = pressMods_;
        drag_ = Drag::None;
        {
            const QScopedValueRollback press(pressOpens_, true), controls(controlsOpen_, true);
            emit freeTransformRequested();
        }
        if (!isTransforming()) return;
        pointerPress(from, pressure, Qt::LeftButton, pressed, false);
        if (drag_ == Drag::None) return;
        if (moveControl_ < 8 || moveControl_ == kMoveControlTurn) { // la bande va plus loin que la poignée de la boîte ouverte
            const TransformState& t = tools_->transform;
            transformPart_ = moveControl_ == kMoveControlTurn ? int(TransformRotate) : moveControl_;
            pressDoc_ -= std::exchange(transformGrab_, {});
            if (transformPart_ < 8 && !t.warp) {
                transformGrab_ = t.map(boxHandle(t.box, transformPart_)) - pressDoc_;
                pressDoc_ += transformGrab_;
            }
        }
    }
    switch (drag_) {
    case Drag::EditBox: return; // traité plus haut
    case Drag::MoveControl: return;
    case Drag::BrushResize: lastPos_ = pos; resizeBrush(pos, mods); return;
    case Drag::ColorHud: pickHud(pos); break;
    case Drag::TextBox:
    case Drag::TextFrame:
    case Drag::TextSelect: textMove(pos, mods); break;
    case Drag::Slice: sliceMove(pos); break;
    case Drag::Guide: guideMove(pos, mods); break;
    case Drag::RulerZero:
        guideAt_ = rulerZeroAt(pos, mods);
        update();
        break;
    case Drag::RedEye:
        objEnd_ = toDoc(pos);
        update();
        break;
    case Drag::AdjustObject:
        objEnd_ = toDoc(pos);
        update();
        break;
    case Drag::ObjectSelect:
        if (tools_->object.lasso || !moveDrawn(toDoc(pos), objStart_, objEnd_, [this] { return QRectF(objStart_, objEnd_).normalized(); })) objEnd_ = toDoc(pos);
        if (tools_->object.lasso) objPoints_.push_back(objEnd_);
        update();
        break;
    case Drag::Pan: {
        if (birdsEye_) { // le cadre suit le pointeur, même hors de l'image
            birdsEye_->center = birdsEye_->origin + (pos - birdsEye_->press);
            update();
            break;
        }
        const QPointF screen = viewRotation().map(pos), screenDelta = screen - viewRotation().map(lastPos_);
        const QPointF before = offset_;
        panBy(screenDelta);
        flick_.drag(flickNow(), screenDelta);
        pos = unrotate(screen);
        // « Défilement de toutes les fenêtres », ou Maj : les autres vues montrées défilent d'autant de pixels de l'image (PhotoCraft #9144)
        if ((tools_->tool == Tool::Hand || spaceDown_) && (tools_->handScrollAll || (mods & Qt::ShiftModifier))) emit panned((offset_ - before) / zoom_);
        break;
    }
    case Drag::Zoom: zoomMove(pos); break;
    case Drag::Sampler: {
        std::vector<QPoint> points = session_->samplers();
        if (samplerDrag_ < 0 || samplerDrag_ >= static_cast<int>(points.size())) break;
        const QPointF d = toDoc(pos);
        if (tools_->tool == Tool::Eyedropper && !QRectF(session_->docRect()).contains(d)) break; // Pipette : le point reste dans l'image
        QPoint& p = points[static_cast<size_t>(samplerDrag_)];
        p = QPoint(static_cast<int>(std::floor(d.x())), static_cast<int>(std::floor(d.y())));
        // Maj : le point garde sa rangée ou sa colonne, selon le plus grand écart (PhotoCraft #11730)
        // Seule la position après contrainte décide si le point sort du document.
        if (mods & Qt::ShiftModifier) {
            const double dx = std::abs(d.x() - samplerPress_.x()), dy = std::abs(d.y() - samplerPress_.y());
            if (dx > dy) p.setY(samplerAnchor_.y());
            else if (dy > dx) p.setX(samplerAnchor_.x());
        }
        session_->setSamplers(std::move(points), false);
        update();
        break;
    }
    case Drag::Rotate: {
        // Angle balayé autour du centre, à l'écran ; Maj : par pas de 15°, comme dans Photoshop
        const QPointF c = QRectF(viewRect()).center();
        const QPointF now = viewRotation().map(pos);
        const double swept = qRadiansToDegrees(std::atan2(now.y() - c.y(), now.x() - c.x()) - std::atan2(rotateStart_.y() - c.y(), rotateStart_.x() - c.x()));
        double angle = rotateStartAngle_ + (viewFlipped_ ? -swept : swept);
        if (mods & Qt::ShiftModifier) angle = std::round(angle / 15.0) * 15.0;
        setViewAngle(angle);
        lastPos_ = unrotate(now);
        return;
    }
    case Drag::Paint: {
        const QPointF raw = toDoc(pos), d = constrainStroke(raw, mods & Qt::ShiftModifier);
        QPointF place = d;
        if (tools_->tool == Tool::Pencil) {
            // Le repère place la peinture ; la direction que tient Maj suit le pointeur
            place = pencilGuides(raw);
            if (strokeAxis_) place = strokeAxis_->painted + (strokeAxis_->dir ? *strokeAxis_->dir * QPointF::dotProduct(place - strokeAxis_->painted, *strokeAxis_->dir) : QPointF());
        }
        if (penTap_) {
            // Un stylet tremble toujours un peu : le trait part au quart de pixel, comme dans PhotoCraft
            penTap_->peak = std::max(penTap_->peak, pressure);
            penTap_->read(pressure);
            if ((d - strokeLast_).manhattanLength() <= 0.25) break;
            penTap_.reset();
        }
        strokeLast_ = d;
        strokePlaced_ = place;
        moveNs_ = moveTime();
        paintThrough({place.x(), place.y(), static_cast<float>(pressure), static_cast<double>(moveNs_) / 1e6, pose_.pen, pose_});
        updateBrushOutline(pos);
        showLateStroke();
        break;
    }
    case Drag::Pick: {
        // Pipette : au-delà du bord, chaque mouvement fait défiler d'un pas, sans minuterie (PhotoCraft) ; au-dessus d'une
        // autre vue, elle en prend la couleur, et celle-ci ne défile pas (#27171)
        const QPointF at = viewRotation().map(pos);
        if (tools_->tool == Tool::Eyedropper && viewUnder(at)) {
            pickStart(pos);
            break;
        }
        const auto axis = [](double v, double hi) { return v < 0 ? -std::clamp(-v / 2, 1.0, 32.0) : v > hi ? std::clamp((v - hi) / 2, 1.0, 32.0) : 0.0; };
        // Les barres de défilement sont hors de l'image (PhotoCraft #17713)
        const QSizeF image = insideBars();
        if (scrollInside(QPointF(axis(at.x(), image.width()), axis(at.y(), image.height())))) pos = unrotate(at);
        pickStart(pos);
        break;
    }
    case Drag::Marquee: {
        pressMods_ &= mods; // une touche relâchée puis reprise agit sur la forme
        // Barre d'espace enfoncée : la forme entière se déplace avec le pointeur (Photoshop)
        const bool boxed = tools_->tool != Tool::SingleRowMarquee && tools_->tool != Tool::SingleColumnMarquee;
        if (!boxed || !moveDrawn(toDoc(pos), pressDoc_, currentDoc_, [this] { return QRectF(marqueeRect()); })) currentDoc_ = snapPoint(toDoc(pos));
        if (tools_->tool == Tool::RectMarquee || tools_->tool == Tool::EllipseMarquee)
            showAlignmentGuides(marqueeRect(), false);
        update();
        break;
    }
    case Drag::LiveGradient: liveMove(pos, mods); break;
    case Drag::Gradient:
        if (gradientLive_) {
            gradientDrawMove(pos, mods);
            break;
        }
        // Le glisser commence à 4 points d'écran de l'appui (PhotoCraft) : un clic tremblé ne trace rien
        if (!gradientStarted_ && QLineF(fromDoc(pressDoc_), pos).length() < 4) break;
        gradientStarted_ = true;
        currentDoc_ = toDoc(pos);
        session_->followLinks();
        update();
        break;
    case Drag::Crop: {
        // Toujours mesurer le trajet dans la vue de départ, même après plusieurs déplacements de l'image.
        const QPointF screen = viewRotation().map(pos);
        dragCrop(toDoc(cropPressInverse_.map(screen)), mods);
        pos = unrotate(screen);
        break;
    }
    case Drag::Perspective:
        dragPerspective(toDoc(pos), mods);
        break;
    case Drag::LayerMarquee: {
        const QPointF was = std::exchange(currentDoc_, toDoc(pos));
        // Barre d'espace seule : le cadre se déplace avec le pointeur, à sa taille, et les calques suivent (PhotoCraft #28545)
        if (spaceDown_ && !(mods & (Qt::ShiftModifier | Qt::AltModifier))) pressDoc_ += currentDoc_ - was;
        layerMarqueeLeft_ = layerMarqueeLeft_ || currentDoc_ != layerMarqueePress_;
        if (currentDoc_ != was) {
            pickMarqueeLayers();
            emit layerMarqueeChanged();
        }
        update();
        break;
    }
    case Drag::BackgroundMove:
        currentDoc_ = toDoc(pos);
        update();
        break;
    case Drag::PathMarquee: {
        currentDoc_ = toDoc(pos);
        const QRectF box = QRectF(pressDoc_, currentDoc_).normalized();
        aimMarquee(box);
        update();
        break;
    }
    case Drag::PathClick: currentDoc_ = toDoc(pos); break;
    case Drag::PathEdit:
    case Drag::Freeform:
        pathDrag(toDoc(pos), mods);
        break;
    case Drag::Artboard: artboardDrag(pos, mods); break;
    case Drag::FrameEdit: frameDrag(pos, mods); break;
    case Drag::BoardMove: {
        // Pas entiers ; le calque déplacé devient actif le temps du glisser
        boardCopy_ = (mods & Qt::AltModifier);
        QPointF d = toDoc(pos) - pressDoc_;
        if (!moveBounds_.empty() && (!boardMoved_.isNull() || QLineF(fromDoc(pressDoc_), pos).length() >= 2)) d = snapMove(d);
        QPoint to(static_cast<int>(std::lround(d.x())), static_cast<int>(std::lround(d.y())));
        if (mods & Qt::ShiftModifier) (std::abs(to.x()) >= std::abs(to.y()) ? to.ry() : to.rx()) = 0; // Maj : un seul axe
        if (boardLocked_) {
            boardMoved_ = to;
        } else if (to != boardMoved_) {
            if (session_->doc().activeOrNone() != boardMove_) session_->setActiveLayer(boardMove_);
            session_->moveActiveLayerBy(to.x() - boardMoved_.x(), to.y() - boardMoved_.y());
            boardMoved_ = to;
            updateSmartGuides(to);
        }
        break;
    }
    case Drag::ShapeBox: shapeBoxDrag(pos, mods); break;
    case Drag::TextPath: textPathMove(pos); break;
    case Drag::Shape:
        // La barre d'espace déplace la forme entière
        if (!moveDrawn(toDoc(pos), shapeStart_, shapeEnd_, [this] {
                if (tools_->tool == Tool::Line) return QRectF(shapeStart_, shapeEnd_).normalized();
                const auto b = draggedShape().curveBounds();
                return b ? QRectF(QPointF((*b)[0], (*b)[1]), QPointF((*b)[2], (*b)[3])) : QRectF(shapeStart_, shapeEnd_).normalized();
            }))
            shapeEnd_ = snapPoint(toDoc(pos));
        shapeMods_ = mods;
        if (extras_.smartGuides) pathAlignmentGuides(draggedShape(), false);
        update();
        break;
    case Drag::Patch: {
        QPointF d = toDoc(pos) - pressDoc_;
        if (mods & Qt::ShiftModifier) (std::abs(d.x()) >= std::abs(d.y()) ? d.ry() : d.rx()) = 0; // horizontal ou vertical (PhotoCraft #12129, #33331)
        patchOffset_ = QPoint(static_cast<int>(std::lround(d.x())), static_cast<int>(std::lround(d.y())));
        if (const img::Rect b = session_->doc().selection().bounds(), all = session_->doc().bounds(); !b.empty()) {
            // La Pièce reste entière dans l'image ; le Déplacement basé sur le contenu y laisse au moins un pixel, ce qui dépasse
            // est perdu (PhotoCraft #12453)
            const bool moves = tools_->tool == Tool::ContentAwareMove;
            const int left = moves ? b.w - 1 : 0, top = moves ? b.h - 1 : 0;
            patchOffset_ = {std::clamp(patchOffset_.x(), -b.x - left, all.w - b.right() + left), std::clamp(patchOffset_.y(), -b.y - top, all.h - b.bottom() + top)};
        }
        // Pièce : la réparation suit le pointeur (PhotoCraft patch_preview), un calcul par tour de boucle au plus
        if (tools_->tool == Tool::Patch && !tools_->patch.contentAware && !patchPreviewPending_ &&
            (session_->grayTarget() || formatRefusal(tools_->tool, session_->doc().color.format).isEmpty())) {
            patchPreviewPending_ = true;
            QTimer::singleShot(0, this, [this] {
                patchPreviewPending_ = false;
                if (drag_ == Drag::Patch && session_ && tools_->tool == Tool::Patch) session_->previewPatch(patchOffset_, tools_->patch);
            });
        }
        update();
        break;
    }
    case Drag::Ruler: {
        QPointF d = toDoc(pos);
        if (rulerPart_ == RulerPart::Whole) {
            const QPointF by = d - pressDoc_;
            ruler_ = Ruler{rulerBefore_->start + by, rulerBefore_->end + by, rulerBefore_->protractor ? std::optional(*rulerBefore_->protractor + by) : std::nullopt};
            update();
            emit rulerChanged();
            break;
        }
        const QPointF origin = rulerPart_ == RulerPart::Start ? ruler_->end : ruler_->start;
        if (mods & Qt::ShiftModifier) d = constrainRulerPoint(origin, d);
        (rulerPart_ == RulerPart::Start ? ruler_->start : rulerPart_ == RulerPart::End ? ruler_->end : *ruler_->protractor) = d;
        update();
        emit rulerChanged();
        break;
    }
    case Drag::Transform:
        transformDragged_ = transformDragged_ || toDoc(pos) + transformGrab_ != pressDoc_;
        dragTransform(toDoc(pos), mods);
        break;
    case Drag::ContentMoveBox: contentMoveDrag(toDoc(pos), mods); break;
    case Drag::Puppet: puppetMove(pos, mods); break;
    case Drag::PerspectiveWarp: perspectiveMove(pos, mods); break;
    case Drag::Lasso:
        currentDoc_ = toDoc(pos);
        if (draft_.isOpen()) {
            const img::Point2 at{currentDoc_.x(), currentDoc_.y()};
            draftKeys(mods);
            draftStep(spaceDown_ && draft_.kind() == img::OutlineDraft::Kind::Lasso ? draft_.moveTo(at) : draft_.drag(at, draftKeysOf(mods)));
            updateCursorShape();
            break;
        }
        if (path_.empty() || path_.back() != currentDoc_) path_.push_back(currentDoc_);
        update();
        break;
    case Drag::Note:
        session_->moveNote(noteDrag_, toDoc(pos) - noteGrab_, false);
        noteMoved_ = true;
        break;
    case Drag::Count: break; // le déplacement est appliqué au relâchement
    case Drag::SelectBrush: {
        const auto d = toDoc(pos);
        if (path_.empty() || QLineF(path_.back(), d).length() >= 1.0) addSelectionDab(d);
        break;
    }
    case Drag::Quick: {
        const QPointF d = toDoc(pos);
        if (path_.empty() || QLineF(path_.back(), d).length() >= 1.0) path_.push_back(d);
        update();
        break;
    }
    case Drag::MoveOutline:
    case Drag::MoveSelected:
    case Drag::MoveLayer: {
        if (drag_ == Drag::MoveLayer && lockedDrag_ == LockedDrag::Refused) {
            if (QLineF(pos, fromDoc(pressDoc_)).length() < 2) break;
            drag_ = Drag::None;
            lockedDrag_ = LockedDrag::None;
            updateCursorShape();
            emit message(lockedWhy_);
            break;
        }
        // Déplacement total depuis l'appui, en pixels entiers ; Maj le contraint à un axe ou à 45°
        QPointF d = toDoc(pos) - pressDoc_;
        if (mods & Qt::ShiftModifier) {
            if (std::abs(d.x()) > 2 * std::abs(d.y())) d.setY(0);
            else if (std::abs(d.y()) > 2 * std::abs(d.x())) d.setX(0);
            else {
                const double m = std::max(std::abs(d.x()), std::abs(d.y()));
                d = QPointF(std::copysign(m, d.x()), std::copysign(m, d.y()));
            }
        }
        // L'arrière-plan (Couleurs indexées, Bitmap) se déplace sans magnétisme ni repères commentés
        if (!(drag_ == Drag::MoveLayer && session_->doc().activeLayer() && session_->doc().activeLayer()->background)) {
            d = snapMove(d);
            updateSmartGuides(d);
        }
        const QPoint total(static_cast<int>(std::lround(d.x())), static_cast<int>(std::lround(d.y())));
        // Alt : le calque est dupliqué dès que le pointeur a bougé de 2 points, et la copie se déplace
        if (duplicatePending_ && QLineF(pos, fromDoc(pressDoc_)).length() >= 2.0) {
            duplicatePending_ = false;
            if (session_->duplicateForMove()) {
                snapSkipLayer_ = session_->doc().active();
                moveDuplicated_ = true;
            }
        }
        if (drag_ == Drag::MoveOutline) session_->moveOutlineTo(outlineStart_, total.x(), total.y());
        else if (drag_ == Drag::MoveSelected) session_->moveSelectedTo(total.x(), total.y());
        else if (lockedDrag_ == LockedDrag::None && tools_->outlineLayerDrags) update(); // le calque attend le relâchement
        else if (lockedDrag_ == LockedDrag::None) {
            session_->moveActiveLayerBy(total.x() - moved_.x(), total.y() - moved_.y());
            if (moveCarries_ && total != moved_) session_->moveOutlineTo(moveOutline_, total.x(), total.y(), true);
        }
        moved_ = total;
        outlineDragged_ = outlineDragged_ || !total.isNull();
        break;
    }
    case Drag::None:
        if (tools_->tool == Tool::Frame && !isTransforming() && !spaceDown_) frameCursor(pos);
        if (tools_->tool == Tool::Artboard && !isTransforming() && !spaceDown_) {
            artboardCursor(pos);
            if (artboardPartAt(pos) >= 8 || artboardPartAt(lastPos_) >= 8) update();
        }
        if (tools_->tool == Tool::PerspectiveCrop) perspectiveCursor(pos);
        else if (tools_->tool == Tool::Crop || isTransforming() || camBox_) updateCursorShape();
        if (tools_->tool == Tool::FreeformPen && !spaceDown_ && !isTransforming() && !camBox_ && !freeform_.empty()) {
            currentDoc_ = toDoc(pos);
            update();
        }
        if (tools_->tool == Tool::Gradient && !spaceDown_ && !(mods & (Qt::AltModifier | Qt::ControlModifier)) && !isTransforming())
            setCursor(liveCursor(pos)); // parties de la ligne du dégradé dynamique
        if (extras_.guides && !extras_.lockGuides && grabsGuides(mods)) {
            // Sur un repère : le curseur de déplacement de repère
            const int g = guideAt(pos);
            if (g >= 0) {
                // Le curseur montre le sens du déplacement à l'écran, affichage tourné compris
                const QPointF across = session_->doc().guides[static_cast<size_t>(g)].vertical ? QPointF(1, 0) : QPointF(0, 1);
                const QPointF shown = viewRotation().map(across) - viewRotation().map(QPointF());
                setCursor(std::abs(shown.x()) >= std::abs(shown.y()) ? Qt::SplitHCursor : Qt::SplitVCursor);
            }
            else if (cursor().shape() == Qt::SplitHCursor || cursor().shape() == Qt::SplitVCursor) updateCursorShape();
        }
        if (extras_.rulers) update(QRect(0, 0, width(), 16) | QRect(0, 0, 16, height()));
        if (draft_.isOpen()) {
            draftKeys(mods); // Alt relâché hors de la fenêtre : le Lasso se ferme
            const QPointF d = toDoc(pos);
            draftStep(draft_.hover({d.x(), d.y()}, draftKeysOf(mods)));
        } else if (polygon_) {
            currentDoc_ = toDoc(pos);
            if (magnetic_) magnetic_->move({currentDoc_.x(), currentDoc_.y()}, magneticSettings(pressure),
                                             img::MagneticOutline::spacing(tools_->magneticSettings().frequency, zoom_, magnetic_->down()));
            update();
        }
        if (tools_->tool == Tool::PerspectiveCrop && pclicks_.size() >= 2) update(); // l'aperçu suit le pointeur
        if ((tools_->tool == Tool::Pen || tools_->tool == Tool::CurvaturePen) && tools_->rubberBand && penSub_ >= 0) {
            currentDoc_ = toDoc(pos); // Élastique : le segment suivant suit le pointeur
            update();
        }
        updateBrushOutline(pos);
        break;
    }
    const bool moved = pos != lastPos_;
    lastPos_ = pos;
    pressure_ = pressure;
    syncBrushPreview(moved);
    syncQuickCursor();
    // Outil Déplacement : la flèche vient et part avec la zone vide d'un plan de travail ; le curseur d'un repère reste
    if (tools_->tool == Tool::Move && drag_ == Drag::None && !isTransforming() && !spaceDown_ && cursor().shape() != Qt::SplitHCursor &&
        cursor().shape() != Qt::SplitVCursor)
        updateCursorShape();
    if ((tools_->tool == Tool::Count || tools_->tool == Tool::Slice || tools_->tool == Tool::SliceSelect || (ToolState::typeTool(tools_->tool) && (!text_ || text_->t.box)) || (outlineTool() && !(mods & Qt::ControlModifier))) && drag_ == Drag::None) updateCursorShape();
    // Un repère survolé avec Ctrl garde son curseur
    else if ((otherCursorFollows() || outlineTool() || lineMarquee()) && drag_ == Drag::None && !spaceDown_ && cursor().shape() != Qt::SplitHCursor && cursor().shape() != Qt::SplitVCursor) updateCursorShape();
    // Alt tenu avec un outil de forme : la Pipette vient et part avec les pixels à prélever
    else if (ToolState::shapeTool(tools_->tool) && (mods & Qt::AltModifier) && drag_ == Drag::None && !spaceDown_) updateCursorShape();
    syncObjectFinder();
    updateHoverOutline();
    if (!edgeTimer_.isActive() && scrollsAtEdge() && !edgeDepth(viewRotation().map(pos)).isNull()) {
        edgeClock_.start();
        edgeTimer_.start();
    }
}

QPointF CanvasWidget::edgeDepth(QPointF screen) const
{
    const double lead = extras_.rulers ? 16 : 0;
    const QRectF view(lead, lead, width() - lead - (vbar_ && vbar_->isVisible() ? vbar_->width() : 0), height() - lead - (hbar_ && hbar_->isVisible() ? hbar_->height() : 0));
    const double band = std::min(32.0, std::min(view.width(), view.height()) / 4);
    const auto axis = [band](double v, double lo, double hi) { return v - std::clamp(v, lo + band, std::max(lo + band, hi - band)); };
    return QPointF(axis(screen.x(), view.left(), view.right()), axis(screen.y(), view.top(), view.bottom()));
}

// Les glissers qui suivent le document ; ni la main, le zoom sans rectangle et la rotation, ni les points, comptages, notes et repères
bool CanvasWidget::scrollsAtEdge() const
{
    switch (drag_) {
    case Drag::Crop:
        return cropPart_ == CropNew || cropPart_ == CropLine ||
               (cropPart_ == CropMove && tools_->crop.classic) ||
               (cropPart_ < CropMove && (tools_->crop.classic || !tools_->crop.autoCenter));
    case Drag::Pan:
    case Drag::MoveControl:
    case Drag::Rotate:
    case Drag::Pick:
    case Drag::Sampler:
    case Drag::Count:
    case Drag::Note:
    case Drag::RulerZero:
    case Drag::Guide: return false;
    case Drag::Zoom: return zoomGesture_ == ZoomGesture::Marquee && !zoomOutGesture_; // le rectangle de zoom (PhotoCraft #28540)
    case Drag::None: return hover_ && (polygon_ || magnetic_ || /* PhotoCraft #17239 */ ((tools_->tool == Tool::Pen || tools_->tool == Tool::CurvaturePen) && tools_->rubberBand && penSub_ >= 0)); // le segment élastique
    default: return true;
    }
}

QSizeF CanvasWidget::insideBars() const
{
    return {double(width() - (vbar_ && vbar_->isVisible() ? vbar_->width() : 0)), double(height() - (hbar_ && hbar_->isVisible() ? hbar_->height() : 0))};
}

bool CanvasWidget::edgeScroll(double seconds)
{
    if (!scrollsAtEdge()) return false;
    const QPointF at = viewRotation().map(lastPos_), past = edgeDepth(at);
    // 120 points par seconde, 12 de plus par point de profondeur, 2400 au plus
    const auto axis = [seconds](double d) { return d == 0 ? 0.0 : std::copysign(std::min(120 + 12 * std::abs(d), 2400.0) * seconds, d); };
    QPointF step(axis(past.x()), axis(past.y()));
    // Maj double la vitesse pendant le tracé d'une sélection (PhotoCraft #13024)
    const bool selecting = drag_ == Drag::Marquee || drag_ == Drag::Lasso || drag_ == Drag::ObjectSelect || drag_ == Drag::Quick;
    if (selecting && (mods_ & Qt::ShiftModifier)) step *= 2;
    if (!scrollInside(step)) return false;
    pointerMove(unrotate(at), pressure_, mods_);
    return true;
}

// Fait défiler la vue vers step sans dépasser l'image ; une image qui tient dans la vue ne bouge pas
bool CanvasWidget::scrollInside(QPointF step)
{
    const QRectF image = viewRotation().mapRect(QRectF(offset_, QSizeF(session_->doc().width() * zoom_, session_->doc().height() * zoom_)));
    const double w = width() - (vbar_ && vbar_->isVisible() ? vbar_->width() : 0), h = height() - (hbar_ && hbar_->isVisible() ? hbar_->height() : 0);
    const auto axis = [](double d, double lo, double hi, double size) {
        if (hi - lo <= size) return 0.0;
        return d > 0 ? std::min(d, std::max(hi - size, 0.0)) : std::max(d, std::min(lo, 0.0));
    };
    step = QPointF(axis(step.x(), image.left(), image.right(), w), axis(step.y(), image.top(), image.bottom(), h));
    if (std::abs(step.x()) < 1e-3 && std::abs(step.y()) < 1e-3) return false;
    panBy(-step);
    return true;
}

void CanvasWidget::pointerRelease()
{
    const auto settle = qScopeGuard([this] {
        if (drafted_) update(); // l'image exacte, à la place des ébauches du geste
    });
    const auto erase = qScopeGuard([self = QPointer(this)] { if (self && self->tools_->heldErase != self->eraseHeld_) self->holdErase(self->eraseHeld_); });
    const auto notify = qScopeGuard([this] { emit canvasReleased(); });
    const auto released = qScopeGuard([this] { diagnostics::record("pointer.release", session_, tools_); });
    const auto finder = qScopeGuard([this] { syncObjectFinder(); });
    // Le calque déplacé n'est écarté du magnétisme que pendant son geste : un repère tiré ensuite s'aimante aussi à lui (PhotoCraft #25450)
    const auto endSnapSkip = qScopeGuard([this] { snapSkipLayer_ = -1; });
    const auto forgetMove = qScopeGuard([this] { moveBefore_.clear(); });
    if (drag_ == Drag::MoveLayer && lockedDrag_ != LockedDrag::None) {
        const bool dragged = lockedDrag_ == LockedDrag::Shown && outlineDragged_;
        drag_ = Drag::None;
        lockedDrag_ = LockedDrag::None;
        moved_ = {};
        outlineDragged_ = false;
        updateCursorShape();
        if (dragged) return lockedAlert();
    }
    if (!smartGuides_.empty() || !smartGaps_.empty() || !alignedBoards_.empty() || moveDuplicated_) {
        alignedBoards_.clear();
        smartGuides_.clear();
        smartGaps_.clear();
        moveDuplicated_ = false;
        update();
    }
    if (drag_ == Drag::EditBox) {
        drag_ = Drag::None;
        if (editBox_ && *editBox_ != editFrom_ && editBoxChanged_) editBoxChanged_(*editBox_);
        return;
    }
    if (birdsEye_) endBirdsEye(true);
    // La Main lâchée en mouvement : la vue continue. Pas quand toutes les fenêtres défilent (PhotoCraft #32982)
    if (const bool all = (tools_->tool == Tool::Hand || spaceDown_) && (tools_->handScrollAll || ((mods_ | pressMods_) & Qt::ShiftModifier));
        drag_ == Drag::Pan && tools_->flickPanning && !cropPending() && !all && flick_.release(flickNow())) {
        flickRest_ = {};
        flickOffset_ = offset_;
        flickZoom_ = zoom_;
        flickTimer_.start();
    } else if (drag_ == Drag::Pan) flick_.stop();
    if (drag_ == Drag::MoveControl) {
        // Un simple clic sur une poignée ou dans la bande de rotation ouvre la boîte telle quelle, à tout zoom (PhotoCraft #26897) ;
        // des pixels qui flottent, eux, attendent un glisser
        drag_ = Drag::None;
        if (moveControl_ != 8 && !session_->hasFloatingPixels()) {
            const QScopedValueRollback controls(controlsOpen_, true);
            emit freeTransformRequested();
        }
        return;
    }
    if (drag_ == Drag::Transform) {
        drag_ = Drag::None;
        if (frameTransform_) {
            commitTransform();
            return;
        }
        // Un simple clic hors de la boîte ; tout près d'une boîte droite en mode libre, elle reste ouverte
        if (const TransformState& t = tools_->transform; transformPart_ == TransformRotate && !transformDragged_ && !t.warp && pressMods_ == Qt::NoModifier) {
            const std::array<QPointF, 4> q{t.map(t.box.topLeft()), t.map(t.box.topRight()), t.map(t.box.bottomRight()), t.map(t.box.bottomLeft())};
            bool upright = true;
            for (size_t i = 0; i < 4; ++i) {
                const QPointF side = q[(i + 1) % 4] - q[i];
                upright = upright && std::min(std::abs(side.x()), std::abs(side.y())) <= 1e-6;
            }
            const bool holds = transformMode_ == TransformMode::Free && !t.contentAware && upright && transformDistanceDecides();
            if (!holds && clickAppliesTransform(pressDoc_)) {
                applyTransform();
                return;
            }
        }
        releaseWarp();
        emit transformChanged(); // Propriétés attend la fin du glissement
        if (const int notice = std::exchange(heldNotice_, 0)) emit filterNoticeRequested(notice);
        return;
    }
    if (drag_ == Drag::ContentMoveBox) {
        drag_ = Drag::None;
        keepContentMoveStep();
        return;
    }
    if (drag_ == Drag::BrushResize || drag_ == Drag::ColorHud) {
        gestureRelease();
        return;
    }
    if (drag_ == Drag::Zoom) {
        zoomRelease();
        return;
    }
    if (drag_ == Drag::TextBox || drag_ == Drag::TextSelect || drag_ == Drag::TextFrame) {
        textRelease();
        return;
    }
    if (drag_ == Drag::Slice) {
        sliceRelease();
        return;
    }
    if (drag_ == Drag::Guide) {
        guideRelease(lastPos_);
        return;
    }
    if (drag_ == Drag::RulerZero) { // ramené sur le coin, le point zéro reste où il était
        drag_ = Drag::None;
        if (rulerAt(lastPos_) != 3) session_->setRulerZero(guideAt_);
        updateCursorShape();
        update();
        return;
    }
    if (drag_ == Drag::RedEye) {
        drag_ = Drag::None;
        update();
        // Moins de 3 pixels d'écran : un clic
        if (QLineF(fromDoc(objStart_), fromDoc(objEnd_)).length() < 3) {
            const QPoint at(static_cast<int>(std::floor(objStart_.x())), static_cast<int>(std::floor(objStart_.y())));
            session_->redEye(at, tools_->redEye.pupil, tools_->redEye.darken);
        } else {
            const QRectF r = QRectF(objStart_, objEnd_).normalized();
            const QRect box(QPoint(static_cast<int>(std::floor(r.left())), static_cast<int>(std::floor(r.top()))),
                            QPoint(static_cast<int>(std::ceil(r.right())) - 1, static_cast<int>(std::ceil(r.bottom())) - 1));
            session_->redEye({}, tools_->redEye.pupil, tools_->redEye.darken, box);
        }
        return;
    }
    if (drag_ == Drag::ObjectSelect) {
        drag_ = Drag::None;
        finishObjectSelect();
        update();
        return;
    }
    if (drag_ == Drag::AdjustObject) {
        drag_ = Drag::None;
        finishAdjustObject();
        update();
        return;
    }
    if (drag_ == Drag::LayerMarquee) {
        endLayerMarquee();
        return;
    }
    if (drag_ == Drag::BackgroundMove) {
        drag_ = Drag::None;
        if (QLineF(fromDoc(pressDoc_), fromDoc(currentDoc_)).length() >= 2) {
            if (backgroundAlert_) emit message(tr("Impossible de déplacer le calque : sa position est verrouillée."));
            else emit convertBackgroundRequested();
        }
        return;
    }
    if (std::exchange(pathMissed_, false) && (drag_ == Drag::PathMarquee || drag_ == Drag::None) && tools_->tool == Tool::DirectSelection &&
        QLineF(fromDoc(pressDoc_), lastPos_).length() <= 6) {
        drag_ = Drag::None;
        clickOtherShape(fromDoc(pressDoc_));
        emit pathSelectionChanged();
        update();
        return;
    }
    if (drag_ == Drag::PathMarquee) {
        drag_ = Drag::None;
        emit pathSelectionChanged();
        update();
        return;
    }
    if (drag_ == Drag::PathClick) {
        // Sélection de tracé hors de tout composant : un clic choisit la forme, même par un trou, ou aucun calque dans le
        // vide (sauf avec Maj) ; un glisser ne fait rien (PhotoCraft path_selection_finish, #13272)
        const QPointF travel = currentDoc_ - pressDoc_;
        drag_ = Drag::None;
        pathLent_ = false;
        if (std::abs(travel.x()) + std::abs(travel.y()) < 0.5) {
            const img::Layer* own = session_->doc().activeLayer();
            if (const int hit = shapeLayerAt(pressDoc_); hit >= 0) session_->setActiveLayer(hit);
            else if (!tools_->pathAllLayers && !(pressMods_ & (Qt::ShiftModifier | Qt::AltModifier)) && own && own->shape &&
                     session_->editedPath() == Session::kLayerPath && shapeLayerAt(pressDoc_, true, true) >= 0) {
                // « Calques actifs » : la forme d'un autre calque ne devient pas active, mais le tracé de celle qui l'est n'est
                // plus sélectionné (PhotoCraft #27735)
                putShapeAway(own->uid);
                emit pathSelectionChanged();
            } else if (tools_->pathAllLayers && !(pressMods_ & Qt::ShiftModifier)) session_->deselectLayers();
        }
        updateCursorShape();
        update();
        return;
    }
    if (drag_ == Drag::PathEdit || drag_ == Drag::Freeform) {
        pathRelease();
        letTypePathGo();
        return;
    }
    letTypePathGo(); // un geste refusé
    if (drag_ == Drag::Puppet) {
        drag_ = Drag::None;
        if (isPuppetWarping()) puppetRelease();
        return;
    }
    if (drag_ == Drag::PerspectiveWarp) {
        drag_ = Drag::None;
        if (isPerspectiveWarping()) perspectiveRelease();
        return;
    }
    if (drag_ == Drag::LiveGradient) {
        drag_ = Drag::None;
        liveRelease();
        emit gradientGestureChanged();
        return;
    }
    if (drag_ == Drag::Gradient && gradientLive_) {
        drag_ = Drag::None;
        gradientDrawRelease();
        emit hoverChanged(toDoc(unrotate(hoverAt_))); // le panneau Informations quitte l'appui
        emit gradientGestureChanged();
        return;
    }
    const Drag was = drag_;
    drag_ = Drag::None;
    if (was == Drag::Artboard) {
        artboardRelease();
        return;
    }
    if (was == Drag::FrameEdit) {
        frameRelease();
        return;
    }
    if (was == Drag::BoardMove) {
        if (boardLocked_) {
            if (!boardMoved_.isNull()) emit refused(tr("Impossible de déplacer le plan de travail, car il est verrouillé."));
        } else if (!boardMoved_.isNull()) {
            if (boardCopy_) session_->copyMovedArtboard(boardMoved_);
            session_->fitArtboards(tr("Déplacement"));
        }
        boardMove_ = -1;
        update();
        return;
    }
    if (was == Drag::Crop) {
        endCropDrag();
        return;
    }
    if (was == Drag::ShapeBox) {
        shapeBoxRelease();
        return;
    }
    if (was == Drag::TextPath) {
        textPathRelease();
        return;
    }
    if (was == Drag::Shape && tools_->tool == Tool::Artboard) {
        // Le rectangle tracé, en pixels entiers ; un glisser trop court ne fait rien
        const QRectF r = QRectF(shapeStart_, shapeEnd_).normalized();
        const QRect px(QPoint(static_cast<int>(std::lround(r.left())), static_cast<int>(std::lround(r.top()))),
                       QPoint(static_cast<int>(std::lround(r.right())) - 1, static_cast<int>(std::lround(r.bottom())) - 1));
        if (px.width() >= 1 && px.height() >= 1 && QLineF(fromDoc(shapeStart_), fromDoc(shapeEnd_)).length() >= 3) {
            session_->makeArtboard(px, QString::fromStdString(img::nextArtboardName(session_->doc(), tr("Plan de travail").toStdString())), tools_->artboard.next);
            emit toolOptionsChanged();
        }
        update();
        return;
    }
    if (was == Drag::Shape && tools_->tool == Tool::Frame) {
        commitFrame(draggedShape());
        update();
        return;
    }
    if (was == Drag::Shape) {
        // Un clic sans glisser ouvre la boîte « Créer un rectangle »… comme dans Photoshop
        if (QLineF(fromDoc(shapeStart_), fromDoc(shapeEnd_)).length() < 3) {
            if (!clickInActiveShape(shapeStart_)) emit shapeDialogRequested(shapeStart_);
        } else {
            std::optional<img::LiveShape> live;
            const img::Path shape = draggedShape(&live);
            commitShape(shape, live);
        }
        update();
        return;
    }
    switch (was) {
    case Drag::Patch: {
        const QPoint off = patchOffset_;
        endPatchDrag(); // le calcul exact repart des pixels d'origine
        if (!off.isNull()) {
            const QString why = session_->grayTarget() ? QString() : formatRefusal(tools_->tool, session_->doc().color.format);
            if (!why.isEmpty()) {
                emit refused(why);
            } else if (awaitsPixels() && !pixelsForDrop(off)) { // un texte ou un objet dynamique, resté tel quel
            } else if (tools_->tool == Tool::ContentAwareMove) {
                // Transformer en cas de dépôt : une boîte sur la pièce d'abord ; sinon le déplacement tout de suite
                if ((!tools_->patch.transformOnDrop || !beginContentMoveBox(off)) && !refusedEmptyArea(off)) {
                    QString why;
                    QApplication::setOverrideCursor(Qt::WaitCursor);
                    const bool done = session_->contentAwareMove(off, tools_->patch, {}, &why);
                    QApplication::restoreOverrideCursor();
                    if (!done && !why.isEmpty()) emit message(why);
                }
            } else {
                if (tools_->patch.contentAware || !refusedEmptyArea(off)) session_->patch(off, tools_->patch);
            }
        } else {
            emit message(tr("Faites maintenant glisser la sélection sur une autre zone.")); // un clic seul ne change rien (PhotoCraft #1715)
        }
        break;
    }
    case Drag::Sampler: {
        // Un point lâché hors de l'image est supprimé, comme dans Photoshop
        std::vector<QPoint> points = session_->samplers();
        if (samplerDrag_ >= 0 && samplerDrag_ < static_cast<int>(points.size()) &&
            !session_->docRect().contains(points[static_cast<size_t>(samplerDrag_)])) {
            points.erase(points.begin() + samplerDrag_);
            session_->setSamplers(std::move(points), false);
            if (!samplerNew_) session_->commitSamplers(Session::SamplerStep::Delete); // jamais posé : pas d'étape
        } else if (samplerDrag_ >= 0) {
            // Un simple clic sur un point est aussi une étape (PhotoCraft #11728)
            session_->commitSamplers(samplerNew_ ? Session::SamplerStep::New : Session::SamplerStep::Drag);
            if (samplerNew_) emit samplerPlaced();
        }
        samplerDrag_ = -1;
        update();
        break;
    }
    case Drag::Perspective:
        // Un simple clic sans cadre pose un coin ; au quatrième, le quadrilatère est fait, dans l'ordre des clics
        if (!pquad_ && pquadPart_ == -1) {
            pclicks_.push_back(pressDoc_);
            if (pclicks_.size() == 4) {
                img::Quad q;
                for (size_t i = 0; i < 4; ++i) q[i] = {pclicks_[i].x(), pclicks_[i].y()};
                pclicks_.clear();
                pquad_ = q;
            }
        } else if (pquad_ && pquadPart_ == -2) {
            // Un glisser sans surface ne fait pas de cadre et laisse les coins déjà cliqués (PhotoCraft #13065)
            const img::Quad& q = *pquad_;
            if (q[1][0] - q[0][0] <= 0 || q[2][1] - q[1][1] <= 0) pquad_.reset();
            else pclicks_.clear();
        }
        pquadPart_ = -1;
        updateCursorShape();
        update();
        emit transformChanged();
        break;
    case Drag::Ruler:
        // Un simple clic garde la règle qui était là (PhotoCraft #11980)
        drag_ = Drag::None;
        if (ruler_ && (rulerPart_ == RulerPart::Protractor ? QLineF(ruler_->start, *ruler_->protractor) : QLineF(ruler_->start, ruler_->end)).length() < 0.5)
            ruler_ = rulerBefore_;
        update();
        emit rulerChanged();
        break;
    case Drag::Paint:
        finishPaint(true);
        break;
    case Drag::Marquee:
        outlineGesture_.reset();
        // Un clic sur la première ligne d'un rectangle choisi à 100 %, que l'appui a manquée (overOutline), désélectionne aussi
        if (const img::Rect b = session_->doc().selection().bounds(); lineMarquee() && dragOp_ == img::Mask::Op::Replace && b.w > 1 && b.h > 1 &&
            QLineF(fromDoc(pressDoc_), fromDoc(currentDoc_)).length() < 3 && lineSelected(marqueeRect())) dropSelection();
        else finishMarquee();
        break;
    case Drag::Lasso:
        outlineGesture_.reset();
        if (draft_.isOpen()) {
            draftKeys(mods_); // Alt au relâchement : segments droits, un sommet par clic tant qu'il est tenu
            const auto step = draft_.release({currentDoc_.x(), currentDoc_.y()}, draftKeysOf(mods_));
            // Un clic du Lasso, sans contour, désélectionne ; il garde la sélection s'il devait la combiner (#13612)
            const bool click = step == img::OutlineDraft::Step::Cancelled && tools_->tool == Tool::Lasso && dragOp_ == img::Mask::Op::Replace;
            draftStep(step);
            if (click) dropSelection();
            break;
        }
        finishLasso();
        break;
    case Drag::Note:
        if (noteMoved_) session_->commit(tr("Déplacer l'annotation"));
        noteMoved_ = false;
        noteDrag_ = -1;
        break;
    case Drag::Count:
        if (countDrag_.first >= 0) session_->moveCount(countDrag_.first, countDrag_.second, countPixel(toDoc(lastPos_)));
        else {
            session_->addCount(countPixel(toDoc(lastPos_)));
            emit showCountsRequested();
        }
        countDrag_ = {-1, -1};
        updateCursorShape();
        break;
    case Drag::SelectBrush: {
        if (!path_.empty()) selectBrushEnd_ = path_.back();
        path_.clear();
        auto stroke = std::move(selectBrushStroke_);
        if (stroke) session_->selectionBrush(stroke->finish());
        update();
        break;
    }
    case Drag::Quick: {
        const auto points = std::exchange(path_, {});
        update();
        if (points.empty()) break;
        const bool selected = session_->doc().hasSelection();
        const bool plainNew = tools_->quick.op == img::Mask::Op::Replace && !(pressMods_ & (Qt::ShiftModifier | Qt::AltModifier));
        const auto inside = [this](QPointF p) {
            return session_->doc().selection().at(static_cast<int>(std::floor(p.x())), static_cast<int>(std::floor(p.y()))) > 0;
        };
        // En mode Nouvelle sélection, cliquer à l'intérieur désélectionne et glisser à l'intérieur
        // déplace le contour. Un trait qui en sort ajoute à la sélection (PhotoCraft #12925).
        if (plainNew && selected && inside(points.front())) {
            if (points.size() == 1) {
                dropSelection();
                break;
            }
            if (inside(points.back())) {
                const QPoint delta = (points.back() - points.front()).toPoint();
                if (!delta.isNull()) {
                    session_->moveOutlineTo(session_->doc().selection(), delta.x(), delta.y());
                    session_->endMoveOutline();
                    recordMove(delta, recorder::Op::Outline);
                }
                break;
            }
            quickOp_ = img::Mask::Op::Add;
        }
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const bool done = session_->quickSelection(points, tools_->quick.brush.size, tools_->quick.allLayers, quickOp_, tools_->quick.enhanceEdge);
        QApplication::restoreOverrideCursor();
        if (done && recorder::on()) {
            std::vector<std::array<double, 2>> at;
            for (const QPointF& p : points) at.push_back({p.x(), p.y()});
            recorder::add({.kind = recorder::Kind::QuickSelect, .v = {double(quickOp_), tools_->quick.brush.size, double(tools_->quick.allLayers + 2 * tools_->quick.enhanceEdge)}, .text = img::atn::pointsText(at)});
        }
        if (done && plainNew && !selected) {
            tools_->quick.op = img::Mask::Op::Add;
            emit toolOptionsChanged();
        }
        break;
    }
    case Drag::MoveLayer:
        if (!moved_.isNull()) {
            if (tools_->outlineLayerDrags) {
                session_->moveActiveLayerBy(moved_.x(), moved_.y());
                if (moveCarries_) session_->moveOutlineTo(moveOutline_, moved_.x(), moved_.y(), true);
            }
            session_->commitMove(tr("Déplacement"), true);
            recordMove(moved_, (moveCopies_ ? recorder::Op::Copy : 0) | (moveCarries_ ? recorder::Op::WithSelection : 0));
        }
        moveOutline_ = {};
        break;
    case Drag::MoveSelected:
        session_->endMoveSelected();
        if (moved_.isNull()) break;
        recordPiece(moved_, moveCopies_, moveResumes_);
        break;
    case Drag::MoveOutline:
        if (!moved_.isNull()) {
            session_->endMoveOutline();
            recordMove(moved_, recorder::Op::Outline);
        } else if (lineMarquee() && !outlineDragged_) { // un clic, pas un glisser revenu à son départ
            dragOp_ = img::Mask::Op::Replace;
            if (lineSelected(marqueeRect())) dropSelection();
            else finishMarquee();
        } else if (tools_->tool == Tool::MagicWand && !outlineDragged_) { // en Bitmap, un clic dans la sélection est refusé aussi (PhotoCraft #27202)
            if (const auto why = formatRefusal(tools_->tool, session_->doc().color.format); !why.isEmpty()) {
                outlineStart_ = {};
                emit refused(why);
            } else dropSelection();
        } else if (tools_->tool != Tool::MagneticLasso && !outlineDragged_) {
            dropSelection(); // un clic dans la sélection, en mode Nouvelle sélection (PhotoCraft #11782, #12853, #18116)
        }
        outlineStart_ = {};
        break;
    case Drag::Bucket: pourBucket(); break;
    case Drag::Gradient: {
        update();
        if (!gradientStarted_) break;
        const bool filled = session_->gradient(pressDoc_, gradientEnd(), gradientOptions(), tools_->gradient.classic);
        session_->followLinks(); // refusé, il ne laisse rien de ce que montraient les vues
        if (filled && recorder::on()) {
            const GradientSettings& g = tools_->gradient;
            const auto rgb = [light = img::linearLight(session_->doc().color.format)](const QColor& c) { return toolRgb(c, light); };
            img::atn::GradientLook look;
            img::setFillGradient(look.fill, g.preset, rgb(tools_->foreground), rgb(tools_->background));
            look.fill.method = g.method;
            look.opacity = g.opacity;
            look.mode = static_cast<int>(g.mode);
            look.transparency = g.transparency;
            const QPointF a = pressDoc_, b = gradientEnd();
            recorder::add({.kind = recorder::Kind::Gradient, .v = {a.x(), a.y(), b.x(), b.y(), double(recorder::Op::Pixels + 10 * static_cast<int>(g.type)), double(g.dither + 2 * g.reverse)}, .text = img::atn::gradientText(look)});
        }
        emit hoverChanged(toDoc(unrotate(hoverAt_)));
        break;
    }
    default:
        break;
    }
    updateCursorShape();
}

void CanvasWidget::pourBucket()
{
    const BucketSettings& b = tools_->bucket;
    img::FillOptions fill;
    fill.opacity = static_cast<float>(b.opacity) / 100.0f;
    fill.mode = usableMode(b.mode, session_->targetHasTransparency(), true);
    const QPoint at(static_cast<int>(std::floor(pressDoc_.x())), static_cast<int>(std::floor(pressDoc_.y())));
    if (session_->bucketFill(at, session_->docColor(toToolColor(tools_->foreground)), b.tolerance, b.contiguous, b.antialias, b.allLayers, fill,
                             b.usePattern ? &tools_->pattern : nullptr)) {
        using Op = recorder::Op;
        const int flags = (b.antialias ? Op::Smooth : 0) | (b.contiguous ? 0 : Op::Scattered) | (b.allLayers ? Op::Merged : 0) | (b.usePattern ? Op::WithPattern : 0);
        recorder::add({.kind = recorder::Kind::Bucket, .v = {double(at.x()), double(at.y()), Op::Pixels, double(b.tolerance), double(flags), double(b.opacity)},
                       .text = img::atn::joined(std::to_string(int(b.mode)), b.usePattern ? tools_->pattern.name : std::string())});
    }
}

// Dégradé classique : le dégradé réglé dans la barre d'options, pour la cible du moment
img::GradientOptions CanvasWidget::gradientOptions() const
{
    const GradientSettings& g = tools_->gradient;
    img::GradientOptions o;
    o.type = g.type;
    o.from = session_->docColor(toRgba8(tools_->foreground));
    o.to = session_->docColor(toRgba8(tools_->background));
    const img::PixelFormat& format = session_->doc().color.format;
    const bool grayChannel = format.mode == img::ColorMode::Grayscale && (format.sample == img::SampleType::U8 || format.sample == img::SampleType::U16) &&
                             !session_->grayTarget() && !session_->inQuickMask();
    o.reverse = g.reverse;
    const bool light = img::linearLight(format);
    const auto rgb = [light](const QColor& c) { return toolRgb(c, light); };
    img::GradientPreset preset = g.preset;
    preset.smoothness = 1; // réglage de l'outil, comme ToolState::gradientStops
    if (session_->grayTarget() || session_->inQuickMask() ||
        !img::setLinearToolGradient(o, format, preset, rgb(tools_->foreground), rgb(tools_->background), g.method, g.transparency))
        o.stops = tools_->gradientStops(grayChannel, light, grayChannel ? img::patternGrayTransform(session_->doc().color).get() : nullptr);
    o.dither = g.dither;
    o.fill.opacity = static_cast<float>(g.opacity) / 100.0f;
    o.fill.mode = usableMode(g.mode, session_->targetHasTransparency(), true);
    const std::vector<img::BlendMode> greyed = img::greyedLayerModes(session_->doc().color.format);
    if (std::find(greyed.begin(), greyed.end(), o.fill.mode) != greyed.end()) o.fill.mode = img::BlendMode::Normal;
    if (g.classic && !session_->grayTarget() && !session_->inQuickMask() && !session_->spotTarget()) {
        // Choisies en CMJN, elles gardent leurs encres : la couleur d'écran que docColor leur donne les retrouve (PhotoCraft #28532)
        const auto ink = [&](const QColor& c, bool background) {
            return tools_->pickedValues(background, img::ColorMode::Cmyk) ? img::codedRgb(session_->docColor(toToolColor(c))) : rgb(c);
        };
        img::setInkToolGradient(o, session_->doc().color, preset, ink(tools_->foreground, false), ink(tools_->background, true), g.method, g.transparency);
    }
    // Masque de fusion : les niveaux de gris de la méthode, tables mesurées de PhotoCraft (#17547, #17548, #18672, #18673)
    if (session_->editingMask() && session_->alphaTarget() < 0 && !session_->inQuickMask()) {
        if (!g.transparency) preset.opacity.clear(); // « Transparence » décochée : opaque partout
        if (auto mask = img::maskToolGradient(preset, rgb(tools_->foreground), rgb(tools_->background), g.method, g.classic,
                                              o.fill.mode == img::BlendMode::Normal, session_->doc().color))
            o.stops = std::move(*mask);
    }
    return o;
}

// ---------------------------------------------------------------- sélection

// Mode de la forme tracée : celui de la barre d'options, ou celui des touches tenues à l'appui
// (Maj : ajouter, Alt : soustraire, Maj + Alt : intersection), comme dans Photoshop.
// « Contour progressif » de la barre d'options, appliqué à la forme avant de la combiner à la sélection
img::Mask CanvasWidget::feathered(const img::Mask& shape) const
{
    const double feather = tools_->selectionSettings().feather;
    return feather > 0 ? img::featherSelection(shape, static_cast<float>(feather), false) : shape;
}

void CanvasWidget::finishObjectSelect()
{
    // Un clic (sans glisser) : l'objet sous le pointeur, avec l'outil de recherche d'objets
    QApplication::setOverrideCursor(Qt::WaitCursor);
    bool done = false, tried = true;
    // Clic : le pointeur n'est jamais allé à plus de 3 pixels d'écran du départ (un lasso revient à son départ)
    double reach = QLineF(fromDoc(objStart_), fromDoc(objEnd_)).length();
    for (const QPointF& q : objPoints_) reach = std::max(reach, QLineF(fromDoc(objStart_), fromDoc(q)).length());
    const bool click = reach < 3;
    if (click) {
        if (tools_->object.finder)
            done = session_->objectSelectionAt(objStart_, tools_->object.allLayers, objOp_, tools_->object.hardEdge, cachedObject(objStart_).get());
        else done = true;
    } else if (tools_->object.lasso) {
        done = session_->objectSelection(QRect(), objPoints_, tools_->object.allLayers, objOp_, tools_->object.subtract, tools_->object.hardEdge);
    } else {
        const QRectF r = QRectF(objStart_, objEnd_).normalized();
        tried = r.width() >= 2 && r.height() >= 2; // un rectangle si mince n'en est pas un
        done = session_->objectSelection(r.toAlignedRect(), {}, tools_->object.allLayers, objOp_, tools_->object.subtract, tools_->object.hardEdge);
    }
    QApplication::restoreOverrideCursor();
    if (!done) {
        // Un clic reste muet : là où le calque actif est vide, l'aide au survol l'a déjà dit (PhotoCraft #6549)
        if (!click && tried) objectNotFoundAlert();
    }
    else if (recorder::on() && (!click || tools_->object.finder)) {
        using Op = recorder::Op;
        const ObjectSelectSettings& o = tools_->object;
        const int flags = (o.allLayers ? Op::SampleAll : 0) + (o.hardEdge ? Op::HardEdge : 0) + (o.subtract ? Op::ObjectSubtract : 0) + (click ? Op::AtPoint : o.lasso ? Op::Lassoed : 0);
        std::vector<std::array<double, 2>> at{{objStart_.x(), objStart_.y()}};
        if (!click && o.lasso) {
            at.clear();
            for (const QPointF& p : objPoints_) at.push_back({p.x(), p.y()});
        } else if (!click) {
            const QRect r = QRectF(objStart_, objEnd_).normalized().toAlignedRect();
            at = {{double(r.x()), double(r.y())}, {double(r.x() + r.width()), double(r.y() + r.height())}};
        }
        recorder::add({.kind = recorder::Kind::ObjectSelect, .v = {double(objOp_), double(flags)}, .text = img::atn::pointsText(at)});
    }
}

// Un cadre où rien n'a été trouvé le dit ; un clic reste muet (PhotoCraft #12861)
void CanvasWidget::objectNotFoundAlert()
{
    const QString key = QStringLiteral("dialogs/objectNotFoundSkip");
    if (QSettings().value(key).toBool()) return;
    auto* box = new QMessageBox(QMessageBox::Information, QStringLiteral("Imagine"),
                                tr("Aucun objet à sélectionner n'a été trouvé. Les contours manquent peut-être de contraste, ou l'objet est trop petit."), QMessageBox::Ok, this);
    box->setObjectName(QStringLiteral("objectNotFound"));
    box->setAttribute(Qt::WA_DeleteOnClose);
    auto* skip = new QCheckBox(tr("Ne plus afficher"));
    box->setCheckBox(skip);
    connect(box, &QDialog::accepted, box, [skip, key] {
        if (skip->isChecked()) QSettings().setValue(key, true);
    });
    box->open();
}

bool CanvasWidget::lineMarquee() const { return tools_->tool == Tool::SingleRowMarquee || tools_->tool == Tool::SingleColumnMarquee; }

// Une rangée ou une colonne déjà choisie en entier : un clic dessus désélectionne (PhotoCraft #18174)
bool CanvasWidget::lineSelected(const QRect& line) const
{
    const img::Mask& mask = session_->doc().selection();
    for (int y = line.top(); y <= line.bottom(); ++y)
        for (int x = line.left(); x <= line.right(); ++x)
            if (mask.at(x, y) < 128) return false;
    return true;
}

bool CanvasWidget::outlineTool() const
{
    switch (tools_->tool) {
    case Tool::RectMarquee:
    case Tool::EllipseMarquee:
    case Tool::Lasso:
    case Tool::PolygonLasso:
    case Tool::MagneticLasso:
    case Tool::MagicWand:
    case Tool::ObjectSelection:
        return true;
    default: return false;
    }
}

img::Mask::Op CanvasWidget::opFor(Qt::KeyboardModifiers mods) const
{
    const bool shift = mods & Qt::ShiftModifier, alt = mods & Qt::AltModifier;
    // Rien à retirer ni à croiser sans sélection : Alt et Maj + Alt gardent le bouton de la barre d'options (PhotoCraft #1106)
    if (alt && !session_->doc().hasSelection()) return tools_->selectionOp;
    if (shift && alt) return img::Mask::Op::Intersect;
    if (shift) return img::Mask::Op::Add;
    if (alt) return img::Mask::Op::Subtract;
    return tools_->selectionOp;
}

QString CanvasWidget::selectionLabel() const
{
    return toolShortName(tools_->tool);
}

QRect CanvasWidget::styledRect(QPointF start, QPointF cur, bool square, bool center, const RectStyle& style)
{
    const QPoint a(static_cast<int>(std::lround(start.x())), static_cast<int>(std::lround(start.y())));
    const QPoint c(static_cast<int>(std::lround(cur.x())), static_cast<int>(std::lround(cur.y())));
    if (style.kind == RectStyle::FixedSize) {
        // Taille fixe : le rectangle suit le pointeur par son coin haut gauche (Alt : par son centre)
        const QSize size(std::max(1, qRound(style.sizeW)), std::max(1, qRound(style.sizeH)));
        const QPoint at = center ? c - QPoint(size.width() / 2, size.height() / 2) : c;
        return QRect(at, size);
    }
    QPoint d = c - a;
    if (style.kind == RectStyle::FixedRatio && style.ratioW > 0 && style.ratioH > 0) {
        // Proportions fixes : le plus grand cadre qui tient dans le tracé (PhotoCraft #18142)
        const double rw = style.ratioW, rh = style.ratioH;
        const double wd = std::min(static_cast<double>(std::abs(d.x())), std::abs(d.y()) * rw / rh);
        d = QPoint(d.x() < 0 ? -static_cast<int>(std::lround(wd)) : static_cast<int>(std::lround(wd)),
                   d.y() < 0 ? -static_cast<int>(std::lround(wd * rh / rw)) : static_cast<int>(std::lround(wd * rh / rw)));
    } else if (square) {
        const int side = std::max(std::abs(d.x()), std::abs(d.y()));
        d = QPoint(d.x() < 0 ? -side : side, d.y() < 0 ? -side : side);
    }
    const QPoint from = center ? a - d : a;
    return QRect(QPoint(std::min(from.x(), a.x() + d.x()), std::min(from.y(), a.y() + d.y())),
                 QPoint(std::max(from.x(), a.x() + d.x()) - 1, std::max(from.y(), a.y() + d.y()) - 1));
}

QRect CanvasWidget::marqueeRect() const
{
    // Touches enfoncées après le début du tracé, ou dès l'appui sans sélection : Maj donne un carré (ou un cercle), Alt trace à
    // partir du centre.
    // Rangée et colonne d'un pixel : pas de style
    if (tools_->tool == Tool::SingleRowMarquee || tools_->tool == Tool::SingleColumnMarquee) {
        // Une rangée ou une colonne d'un pixel sur tout le document, à la position du pointeur
        const img::Document& doc = session_->doc();
        if (tools_->tool == Tool::SingleRowMarquee)
            return QRect(0, std::clamp(static_cast<int>(std::floor(currentDoc_.y())), 0, doc.height() - 1), doc.width(), 1);
        return QRect(std::clamp(static_cast<int>(std::floor(currentDoc_.x())), 0, doc.width() - 1), 0, 1, doc.height());
    }
    if (tools_->tool == Tool::OutlineFill)
        return styledRect(pressDoc_, currentDoc_, mods_ & Qt::ShiftModifier, mods_ & Qt::AltModifier, {});
    const Qt::KeyboardModifiers later = mods_ & ~pressMods_;
    RectStyle style = tools_->selectionTools[tools_->tool].style;
    if (tools_->tool != Tool::RectMarquee && tools_->tool != Tool::EllipseMarquee) style = {};
    if (style.kind == RectStyle::FixedRatio && tools_->tool == Tool::RectMarquee && !(later & Qt::AltModifier))
        return ratioRectInside(pressDoc_, currentDoc_, style.ratioW, style.ratioH, session_->docRect());
    QPointF to = currentDoc_;
    if ((later & Qt::ShiftModifier) && style.kind == RectStyle::Normal) { // le carré du plus petit côté du tracé (PhotoCraft #16790)
        const QPoint a(qRound(pressDoc_.x()), qRound(pressDoc_.y())), d = QPoint(qRound(to.x()), qRound(to.y())) - a;
        const int side = std::min(std::abs(d.x()), std::abs(d.y()));
        to = a + QPoint(d.x() < 0 ? -side : side, d.y() < 0 ? -side : side);
    }
    const QRect r = styledRect(pressDoc_, to, later & Qt::ShiftModifier, later & Qt::AltModifier, style);
    return style.kind == RectStyle::FixedSize && tools_->tool == Tool::RectMarquee ? fixedRectInside(r, session_->docRect()) : r;
}

// Taille fixe : près du bord, le rectangle rentre en entier dans l'image au lieu d'y être coupé ; plus grand qu'elle, il la
// couvre (PhotoCraft #18143)
QRect CanvasWidget::fixedRectInside(QRect r, QRect image)
{
    r.setSize(r.size().boundedTo(image.size()));
    r.moveLeft(std::clamp(r.left(), image.left(), image.right() + 1 - r.width()));
    r.moveTop(std::clamp(r.top(), image.top(), image.bottom() + 1 - r.height()));
    return r;
}

// Proportions fixes : le rectangle garde ses proportions au bord de l'image, au lieu d'y être coupé (PhotoCraft #27082)
QRect CanvasWidget::ratioRectInside(QPointF start, QPointF cur, double rw, double rh, QRect image)
{
    if (!(rw > 0 && rh > 0)) return {};
    const auto held = [&](QPointF p) {
        return QPoint(std::clamp(static_cast<int>(std::lround(p.x())), image.left(), image.right() + 1),
                      std::clamp(static_cast<int>(std::lround(p.y())), image.top(), image.bottom() + 1));
    };
    const QPoint a = held(start), c = held(cur);
    const bool left = cur.x() < start.x(), up = cur.y() < start.y();
    const double roomX = left ? a.x() - image.left() : image.right() + 1 - a.x(), roomY = up ? a.y() - image.top() : image.bottom() + 1 - a.y();
    const double wanted = std::min(static_cast<double>(std::abs(c.x() - a.x())), std::abs(c.y() - a.y()) * rw / rh);
    const double w = std::min({wanted, roomX, roomY * rw / rh});
    const int width = static_cast<int>(std::lround(w)), height = static_cast<int>(std::lround(w * rh / rw));
    return QRect(left ? a.x() - width : a.x(), up ? a.y() - height : a.y(), width, height);
}

// Le geste emprunte le lasso ou la sélection géométrique, sans jamais remplacer ni déplacer la sélection.
void CanvasWidget::outlineMarquee(const QRect& rect)
{
    if (rect.isEmpty()) return;
    const float x = float(rect.x()), y = float(rect.y()), w = float(rect.width()), h = float(rect.height());
    if (tools_->outlineFill.shape != OutlineFillSettings::Shape::Ellipse) {
        paintOutline({{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}});
        return;
    }
    // Un sommet tous les 1,5 px environ sur l'ellipse (PhotoCraft, outline_fill.rs).
    const double a = w / 2., b = h / 2.;
    const double rim = std::numbers::pi * (3 * (a + b) - std::sqrt((3 * a + b) * (a + 3 * b)));
    const int n = static_cast<int>(std::clamp(std::ceil(rim / 1.5), 32., 4096.));
    std::vector<img::PointF> points;
    points.reserve(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const double t = 2 * std::numbers::pi * i / n;
        points.push_back({float(x + a + a * std::cos(t)), float(y + b + b * std::sin(t))});
    }
    paintOutline(points);
}

bool CanvasWidget::canStartOutline()
{
    const auto& o = tools_->outlineFill;
    const auto& doc = session_->doc();
    const bool fresh = o.makesLayer();
    const bool gray = !fresh && session_->grayTarget();
    if (!gray || doc.color.format.mode == img::ColorMode::Bitmap) {
        if (const QString why = formatRefusal(Tool::OutlineFill, doc.color.format); !why.isEmpty()) {
            emit refused(why);
            return false;
        }
    }
    if (fresh && doc.color.format.mode == img::ColorMode::Multichannel) {
        emit message(tr("Impossible de créer un calque en mode Multicouche."));
        return false;
    }
    if (!fresh) {
        const auto deny = [this](Refusal reason) {
            refuse(Tool::OutlineFill, reason);
            return false;
        };
        if (!gray && !doc.hasActive()) return deny(Refusal::NoLayer);
        if (session_->alphaTarget() < 0 && !doc.shown(doc.active())) return deny(Refusal::Hidden);
        if (!gray && !doc.activeLayer()->hasPixels()) return deny(Refusal::Content);
        if (session_->editingDynamicMask()) return deny(Refusal::Dynamic);
        if (session_->targetLocked()) return deny(Refusal::Locked);
        if (o.mode == img::BlendMode::Clear && (gray || !session_->targetHasTransparency())) {
            emit message(tr("Pour effacer, ciblez les pixels d’un calque dont la transparence est déverrouillée."));
            return false;
        }
    }
    return true;
}

void CanvasWidget::paintOutline(const std::vector<img::PointF>& points)
{
    if (points.size() < 3) return;
    const auto& o = tools_->outlineFill;
    img::OutlineFillOptions options;
    options.style = o.style;
    options.width = o.width;
    options.location = o.location;
    options.feather = static_cast<float>(o.feather);
    options.antialias = o.antialias;
    options.average = o.average;
    options.allLayers = o.allLayers;
    options.paint = {static_cast<float>(o.opacity) / 100.f, o.mode};
    const auto result = session_->outlineFill(points, toRgba8(tools_->foreground), toRgba8(tools_->background), options, o.makesLayer());
    if (result.error == img::OutlineResult::NoSample)
        emit refused(tr("Aucun pixel visible dans le contour pour calculer la moyenne. Activez « Tous les calques » pour utiliser l’image visible."));
    else if (result.error == img::OutlineResult::TooLarge)
        emit message(tr("Le contour est trop grand ou trop complexe pour être rempli."));
}

void CanvasWidget::finishMarquee()
{
    update();
    const QRect r = marqueeRect();
    if (tools_->tool == Tool::OutlineFill) return outlineMarquee(r);
    const img::Document& doc = session_->doc();
    if (r.width() <= 0 || r.height() <= 0) {
        // Simple clic : il désélectionne, comme dans Photoshop
        if (dragOp_ == img::Mask::Op::Replace) dropSelection();
        return;
    }
    // Rien de sélectionné : Soustraire fait une nouvelle sélection (PhotoCraft #33059), et Intersection aussi pour une rangée ou
    // une colonne (#18176)
    if (!doc.hasSelection() && (dragOp_ == img::Mask::Op::Subtract || (dragOp_ == img::Mask::Op::Intersect && lineMarquee()))) dragOp_ = img::Mask::Op::Replace;
    const img::Mask shape = tools_->tool == Tool::EllipseMarquee
                                ? img::Mask::ellipse(doc.width(), doc.height(), static_cast<float>(r.x()), static_cast<float>(r.y()),
                                                     static_cast<float>(r.x() + r.width()), static_cast<float>(r.y() + r.height()), tools_->selectionSettings().antialias)
                                : img::Mask::rect(doc.width(), doc.height(), toRect(r));
    const bool had = doc.hasSelection();
    session_->combineSelection(feathered(shape), dragOp_, selectionLabel());
    const int kind = tools_->tool != Tool::EllipseMarquee ? 0 : tools_->selectionSettings().antialias ? 1 : 2;
    const double feather = tools_->selectionSettings().feather;
    recorder::add({.kind = recorder::Kind::Select, .v = {double(kind + 10 * int(dragOp_)), double(r.y()), double(r.x()), double(r.y() + r.height()), double(r.x() + r.width()), recorder::Op::Pixels},
                   .text = feather > 0 ? QString::number(feather).toStdString() : std::string()});
    // Un geste qui ne laisse rien le dit : une ellipse (PhotoCraft #18106), et, quand une sélection existait, un rectangle croisé
    // (#18125), une rangée ou une colonne soustraite ou croisée (#33061)
    if (!doc.hasSelection()) {
        if (tools_->tool == Tool::EllipseMarquee || (had && (dragOp_ == img::Mask::Op::Intersect || (dragOp_ == img::Mask::Op::Subtract && lineMarquee()))))
            emit marqueeFoundNothing();
    } else if (feather > 0 || tools_->tool == Tool::EllipseMarquee || lineMarquee()) {
        // Une ellipse, une rangée ou une colonne le dit aussi sans contour progressif, croisée avec une sélection pâle (PhotoCraft #33069)
        warnIfOutlineHidden(this, session_->doc().selection());
    }
}

// Un clic qui désélectionne
void CanvasWidget::dropSelection()
{
    if (!session_->doc().hasSelection()) return;
    session_->deselect();
    recorder::command("select.deselect");
}

void CanvasWidget::recordMove(QPoint by, int flags) const
{
    recorder::add({.kind = recorder::Kind::Transform, .v = {100, 100, 0, double(by.x()), double(by.y()), double(flags)}});
}

// Les déplacements d'une même pièce font une seule étape, de leur somme ; une pièce recoupée en ouvre une autre
void CanvasWidget::recordPiece(QPoint by, bool copy, bool resumed) const
{
    const auto merge = resumed ? recorder::Merge::Add : recorder::Merge::Start;
    if (copy) recorder::add({.kind = recorder::Kind::CopySelected, .v = {double(by.x()), double(by.y())}}, merge);
    else recorder::add({.kind = recorder::Kind::Transform, .v = {100, 100, 0, double(by.x()), double(by.y()), 0}}, merge);
}

void CanvasWidget::finishLasso()
{
    update();
    const img::Document& doc = session_->doc();
    const std::vector<QPointF> outline = std::exchange(path_, {});
    std::vector<img::PointF> pts;
    pts.reserve(outline.size());
    for (const QPointF& p : outline) pts.push_back(toPointF(p));
    if (tools_->tool == Tool::OutlineFill) return paintOutline(pts);
    // Un geste du Lasso qui ne laisse rien le dit, sauf s'il retirait ou croisait sans sélection (PhotoCraft #34060)
    const bool tells = tools_->tool == Tool::Lasso && (doc.hasSelection() || (dragOp_ != img::Mask::Op::Subtract && dragOp_ != img::Mask::Op::Intersect));
    const img::Mask shape = img::Mask::polygon(doc.width(), doc.height(), pts, tools_->selectionSettings().antialias, img::Mask::Rule::Lasso);
    if (shape.empty()) {
        if (dragOp_ == img::Mask::Op::Replace) dropSelection();
        if (tells && !session_->doc().hasSelection()) emit lassoFoundNothing();
        return;
    }
    // Lasso polygonal : ce qui dépasse de l'image reste au contour, jusqu'à une fois l'image de chaque côté, dans les quatre modes ; le
    // Lasso n'ajoute rien dehors, mais retire et croise ce qui y est déjà. Pas avec un contour progressif (PhotoCraft #18117, #34074)
    const bool reaches = tools_->tool == Tool::PolygonLasso || (tools_->tool == Tool::Lasso && (dragOp_ == img::Mask::Op::Subtract || dragOp_ == img::Mask::Op::Intersect));
    const QRectF frame = QPolygonF(QList<QPointF>(outline.begin(), outline.end())).boundingRect();
    img::Mask wide;
    QPoint origin;
    if (reaches && tools_->selectionSettings().feather <= 0 && !QRectF(session_->docRect()).contains(frame)) {
        const QRect area = frame.toAlignedRect().intersected(session_->outlineRoom());
        for (img::PointF& p : pts) p = {p.x - static_cast<float>(area.x()), p.y - static_cast<float>(area.y())};
        wide = img::Mask::polygon(area.width(), area.height(), pts, tools_->selectionSettings().antialias, img::Mask::Rule::Lasso);
        origin = area.topLeft();
    }
    session_->combineSelection(feathered(shape), dragOp_, selectionLabel(), wide, origin);
    recordPolygon(outline);
    if (tells && !session_->doc().hasSelection()) emit lassoFoundNothing();
    if (tools_->tool == Tool::Patch && session_->doc().hasSelection()) emit message(tr("Faites maintenant glisser la sélection sur une autre zone."));
    // Le Lasso le dit avec ou sans contour progressif (PhotoCraft #34064)
    if (tools_->tool == Tool::Lasso || tools_->selectionSettings().feather > 0) warnIfOutlineHidden(this, session_->doc().selection());
}

img::DraftKeys CanvasWidget::draftKeysOf(Qt::KeyboardModifiers mods) { return {bool(mods & Qt::ShiftModifier), bool(mods & Qt::AltModifier)}; }

// Ce qu'a fait un appel au contour en cours : l'opération se fixe au premier appui, un contour fini se valide
void CanvasWidget::draftStep(img::OutlineDraft::Step step)
{
    using Step = img::OutlineDraft::Step;
    if (step == Step::None) return;
    if (step == Step::Started && tools_->tool != Tool::OutlineFill) {
        // Alt sans sélection n'a rien à retirer : une nouvelle sélection
        const img::DraftKeys keys = draft_.intent();
        dragOp_ = opFor((keys.shift ? Qt::ShiftModifier : Qt::NoModifier) | (keys.alt ? Qt::AltModifier : Qt::NoModifier));
    }
    polygon_ = draft_.isOpen() && (draft_.kind() == img::OutlineDraft::Kind::Polygonal || !draft_.isDown());
    if (const auto end = draft_.band()) currentDoc_ = {end->first, end->second};
    update();
    if (step == Step::Closed || step == Step::Line) {
        path_.clear();
        path_.reserve(draft_.closed().size());
        for (const auto& [x, y] : draft_.closed()) path_.emplace_back(x, y);
    }
    if (step == Step::Closed) finishLasso();
    else if (step == Step::Line) finishLine();
    if (!draft_.isOpen()) updateCursorShape();
}

void CanvasWidget::draftKeys(Qt::KeyboardModifiers mods)
{
    if (draft_.isOpen()) draftStep(draft_.keysChanged(draftKeysOf(mods)));
}

// Lasso, Lasso polygonal et Remplissage de contour : un appui commence le contour, y pose un sommet ou le ferme
void CanvasWidget::draftPress(QPointF pos, Qt::KeyboardModifiers mods)
{
    const QPointF docPos = toDoc(pos);
    const img::Point2 at{docPos.x(), docPos.y()};
    const bool polygonal = tools_->tool == Tool::PolygonLasso, ends = polygonal && (mods & Qt::ControlModifier);
    // Ctrl-clic : son point ferme le tracé, qui demande au moins deux sommets avant lui (PhotoCraft #18112) ; avec un
    // seul, il l'abandonne et désélectionne comme un tracé sans surface (#21652). Au premier appui, il ne pose rien
    if (ends && !draft_.isOpen()) return;
    if (ends && draft_.points().size() < 2) {
        const bool replaces = dragOp_ == img::Mask::Op::Replace;
        cancelPolygon();
        if (replaces) dropSelection();
        return;
    }
    if (!draft_.isOpen()) {
        draft_ = img::OutlineDraft(polygonal ? img::OutlineDraft::Kind::Polygonal : img::OutlineDraft::Kind::Lasso);
        polygonTool_ = tools_->tool;
        path_.clear();
    }
    currentDoc_ = docPos;
    const auto step = ends ? draft_.closeAt(at, draftKeysOf(mods), zoom_)
                           : draft_.press(at, draftKeysOf(mods), zoom_, session_->doc().hasSelection());
    if (draft_.isDown()) drag_ = Drag::Lasso; // avant draftStep : un contour fini n'a plus de geste
    draftStep(step);
}

// Lasso polygonal fini sur deux sommets : une ligne ne sélectionne rien. Une nouvelle sélection vide l'ancienne et le dit,
// un ajout la garde ; les deux font une étape. Retirer et croiser ne font rien (PhotoCraft #18113)
void CanvasWidget::finishLine()
{
    const std::vector<QPointF> line = std::exchange(path_, {});
    if (dragOp_ != img::Mask::Op::Replace && dragOp_ != img::Mask::Op::Add) return;
    const img::Document& doc = session_->doc();
    session_->combineSelection(img::Mask(doc.width(), doc.height()), dragOp_, selectionLabel());
    recordPolygon(line);
    if (dragOp_ == img::Mask::Op::Replace) emit lineFoundNothing();
}

void CanvasWidget::recordPolygon(const std::vector<QPointF>& points) const
{
    if (!recorder::on()) return;
    QStringList xy;
    for (const QPointF& p : points) xy << QString::number(p.x()) << QString::number(p.y());
    recorder::add({.kind = recorder::Kind::Polygon, .v = {double(dragOp_), recorder::Op::Pixels, double(tools_->selectionSettings().antialias), double(tools_->selectionSettings().feather)}, .text = xy.join(QLatin1Char(';')).toStdString()});
}

void CanvasWidget::closePolygon(bool straight)
{
    if (!polygon_) return;
    if (polygonTool_ == Tool::FreeformPen) {
        finishMagneticPen(true, straight);
        return;
    }
    if (draft_.isOpen()) return draftStep(draft_.close());
    polygon_ = false;
    if (magnetic_) {
        const auto points = magnetic_->close(straight, magneticSettings());
        magnetic_.reset();
        path_.clear();
        if (points.size() < 3) {
            update();
            return;
        }
        path_.reserve(points.size());
        for (const auto& [x, y] : points) path_.emplace_back(x, y);
    }
    finishLasso();
    updateCursorShape();
}

// Le cadre et les coins cliqués du Recadrage de perspective appartiennent à leur document (PhotoCraft #7130) ; un lasso ouvert
// tient tant que sa vue se montre (#5015)
void CanvasWidget::dropDrafts()
{
    if (pquad_ || !pclicks_.empty()) cancelCrop();
    if ((polygon_ || draft_.isOpen()) && !isVisible()) cancelPolygon();
}

void CanvasWidget::cancelPolygon()
{
    polygon_ = false;
    if (drag_ == Drag::Lasso && draft_.isOpen()) drag_ = Drag::None;
    draft_.cancel();
    path_.clear();
    magnetic_.reset();
    updateCursorShape();
    update();
}

img::MagneticSettings CanvasWidget::magneticSettings(double pressure) const
{
    const auto& m = tools_->magneticSettings();
    const img::MagneticSettings settings{double(m.width), m.contrast / 100.0f};
    return pen_ && m.pressureWidth && pressure >= 0 ? settings.withPressure(pressure) : settings;
}

std::vector<QPointF> CanvasWidget::magneticOutline() const
{
    std::vector<QPointF> points;
    if (!magnetic_) return points;
    const auto& live = magnetic_->live();
    points.reserve(magnetic_->fixed().size() + live.size());
    for (const auto& [x, y] : magnetic_->fixed()) points.emplace_back(x, y);
    for (size_t i = 1; i < live.size(); ++i) points.emplace_back(live[i].first, live[i].second);
    return points;
}

bool CanvasWidget::nearPolygonStart(QPointF pos) const
{
    const QPointF d = toDoc(pos);
    return draft_.nearStart({d.x(), d.y()}, zoom_);
}

// On peut fermer sur le premier clic ou sur le bord auquel il s'est accroché, dans un carré à l'écran.
bool CanvasWidget::nearMagneticStart(QPointF pos) const
{
    if (!magnetic_) return false;
    const auto view = viewRotation();
    const auto near = [&](img::Point2 point) {
        const auto d = view.map(fromDoc({point.first, point.second})) - view.map(pos);
        return std::abs(d.x()) <= 3.001 && std::abs(d.y()) <= 3.001;
    };
    return (near(magnetic_->start()) || near(magnetic_->fixed().front())) &&
           img::polylineLength(magnetic_->fixed()) + img::polylineLength(magnetic_->live()) > 6 / std::max(zoom_, 0.01);
}

void CanvasWidget::magneticClick(QPointF pos, Qt::KeyboardModifiers mods, double pressure)
{
    const QPointF docPos = toDoc(pos);
    const img::Point2 point{docPos.x(), docPos.y()};
    if (!magnetic_) {
        polygon_ = true;
        polygonTool_ = tools_->tool;
        dragOp_ = opFor(mods);
        path_.clear();
        const auto& doc = session_->doc();
        // PhotoCraft suit la fusion visible en RVB et les pixels du calque actif dans les autres modes.
        img::EdgeTracer tracer({0, 0, doc.width(), doc.height()}, [doc = &doc](img::Rect r, std::vector<img::Rgba8>& out) {
            out.resize(static_cast<size_t>(r.w) * r.h);
            auto* pixels = reinterpret_cast<uint8_t*>(out.data());
            if (doc->color.format.mode == img::ColorMode::Rgb) doc->composite(r, pixels, r.w * 4);
            // Un calque sans pixels à lui, texte, forme, réglage : la fusion visible (PhotoCraft #11686)
            else if (const auto* layer = doc->activeLayer(); !layer || !layer->hasPixels() || layer->text || layer->smart) doc->composite(r, pixels, r.w * 4);
            else layer->pixels.readRect(r.translated(-layer->x, -layer->y), pixels, r.w * 4);
        });
        magnetic_ = std::make_unique<img::MagneticOutline>(std::move(tracer), point, magneticSettings(pressure));
    } else if (nearMagneticStart(pos)) {
        closePolygon(mods & Qt::AltModifier);
        return;
    } else {
        magnetic_->press(point, mods & Qt::AltModifier, magneticSettings(pressure));
    }
    currentDoc_ = docPos;
    update();
}

void CanvasWidget::magneticRelease(QPointF pos, Qt::KeyboardModifiers mods)
{
    if (!magnetic_ || !magnetic_->down()) return;
    const auto d = toDoc(pos);
    magnetic_->release(mods & Qt::AltModifier, {d.x(), d.y()});
    update();
}

QPointF CanvasWidget::gradientEnd() const
{
    if (!(mods_ & Qt::ShiftModifier)) return currentDoc_;
    // Angle arrondi au multiple de 45° le plus proche
    const QPointF d = currentDoc_ - pressDoc_;
    const double step = std::atan(1.0), angle = std::round(std::atan2(d.y(), d.x()) / step) * step;
    // La fin est le pied du pointeur sur ce rayon (PhotoCraft, stroke_constraint snap45)
    const QPointF along(std::cos(angle), std::sin(angle));
    return pressDoc_ + along * QPointF::dotProduct(d, along);
}

// ---------------------------------------------------------------- recadrage

namespace {
constexpr double kHandle = 7; // demi-taille de la zone sensible d'une poignée, en pixels de la vue
}

// Le Rectangle ou l'Ellipse en mode Forme, sur le calque actif qu'il a tracé : ce clic n'ouvre pas la boîte de taille
// (PhotoCraft #13340, #13231)
bool CanvasWidget::clickInActiveShape(QPointF docPos) const
{
    if (tools_->shape.mode != ToolState::ShapeMode::Shape || shapePaintsChannel()) return false;
    const img::Layer* l = session_->doc().activeLayer();
    const img::LiveShape* live = l && l->shape && l->vmask ? img::liveShape(*l->vmask) : nullptr;
    const auto kind = tools_->tool == Tool::Rectangle ? img::LiveShape::Kind::Rect : img::LiveShape::Kind::Ellipse;
    return live && (tools_->tool == Tool::Rectangle || tools_->tool == Tool::EllipseShape) && live->kind == kind && img::liveShapeHolds(*live, docPos.x(), docPos.y());
}

// Un document Bitmap ne se tourne pas : le cadre y reste droit (PhotoCraft #17678)
bool CanvasWidget::cropTurns() const { return session_->doc().color.format.mode != img::ColorMode::Bitmap; }

bool CanvasWidget::cropFromSelection() const
{
    const img::Document& d = session_->doc();
    return tools_->tool == Tool::Crop && !cropEdited_ && d.hasSelection() && !d.selection().bounds().intersected(d.bounds()).empty();
}

img::CropFrame CanvasWidget::cropFrame() const
{
    if (cropEdited_) return crop_;
    const img::Document& d = session_->doc();
    const img::Rect r = d.hasSelection() ? d.selection().bounds().intersected(d.bounds()) : d.bounds();
    const img::CropFrame f = r.empty() ? img::CropFrame{0, 0, double(d.width()), double(d.height())}
                                       : img::CropFrame{double(r.x), double(r.y), double(r.right()), double(r.bottom())};
    // Le cadre d'une sélection garde sa forme ; une proportion ne compte qu'une fois choisie (PhotoCraft #27222)
    if (cropFromSelection()) return f;
    return img::cropAtRatio(f, tools_->crop.ratioOf(QSize(d.width(), d.height()), d.resolution));
}

bool CanvasWidget::cropDeletes() const { return tools_->cropDelete || session_->cropAlwaysDeletes(); }
QRect CanvasWidget::cropRect() const { return toQRect(cropFrame().rounded()); }

bool CanvasWidget::cropHidden() const { return !cropEdited_ && cropHiddenAt_.isValid() && cropHiddenAt_ == session_->docRect().size(); }

// Poignée sous le curseur (0 à 7), intérieur du cadre (déplacement ; un nouveau cadre tant qu'il n'a pas été touché) ou
// extérieur (rotation).
int CanvasWidget::cropPartAt(QPointF pos) const
{
    if (cropHidden()) return CropNew;
    const img::CropFrame f = cropFrame();
    for (const int i : {0, 2, 4, 6, 1, 3, 5, 7}) {
        const img::PointD c = f.corner(i);
        const QPointF h = fromDoc(QPointF(c.x, c.y));
        if (std::abs(pos.x() - h.x()) <= kHandle && std::abs(pos.y() - h.y()) <= kHandle) return i;
    }
    const QPointF p = toDoc(pos);
    const img::PointD q = img::turnedAbout({p.x(), p.y()}, f.center(), -f.angle);
    if (!cropTurns() || (q.x > f.x0 && q.x < f.x1 && q.y > f.y0 && q.y < f.y1)) return cropEdited_ ? CropMove : CropNew;
    return CropTurn;
}

void CanvasWidget::dragCrop(QPointF docPos, Qt::KeyboardModifiers mods)
{
    const img::Document& d = session_->doc();
    const double ratio = tools_->crop.ratioOf(QSize(d.width(), d.height()), d.resolution);
    const bool shift = mods & Qt::ShiftModifier, alt = mods & Qt::AltModifier;
    const bool image = !tools_->crop.classic, centered = image && tools_->crop.autoCenter;
    img::CropFrame next = cropStart_;
    bool whole = cropStart_.angle == 0 && ratio <= 0; // un cadre droit et libre reste sur des pixels entiers
    const auto near = [](QPointF p) { return QPointF(std::round(p.x()), std::round(p.y())); };
    const QPointF by = docPos - cropPress_;
    if (cropPart_ == CropLine) {
        cropTo_ = snapPoint(docPos);
        update();
        return;
    }
    if (cropPart_ == CropMove) {
        // Ses bords et son centre s'aimantent, que le cadre bouge ou l'image dessous ; le plus petit écart l'emporte (PhotoCraft #8580)
        const QPointF corner(cropStart_.x0, cropStart_.y0);
        QPointF moved = image ? corner - by : corner + by;
        const auto pull = [&](bool vertical) {
            const double base = vertical ? moved.x() : moved.y(), len = vertical ? cropStart_.width() : cropStart_.height();
            const double lo = vertical ? moved.y() : moved.x(), hi = lo + (vertical ? cropStart_.height() : cropStart_.width());
            std::optional<double> best;
            for (const double edge : {base, base + len, base + len / 2}) // à distance égale, un bord l'emporte sur le centre
                if (const auto t = snapValue(edge, vertical, SnapAll, {{lo, hi}}); t && (!best || std::abs(*t - edge) < std::abs(*best))) best = *t - edge;
            return best.value_or(0);
        };
        if (cropStart_.angle == 0) {
            const QPointF pulled = snapHeld() ? QPointF() : QPointF(pull(true), pull(false));
            moved = near(moved + pulled);
        }
        const QPointF to = moved - corner;
        next = cropStart_.moved(to.x(), to.y());
        whole = false;
    } else if (cropPart_ == CropNew) {
        const QPointF a = near(snapPoint(cropPress_)), b = near(snapPoint(docPos));
        if (a == b) return;
        next = img::drawnCrop({a.x(), a.y()}, {b.x(), b.y()}, ratio, shift, alt);
        if (cropDeletes()) { // un cadre tracé reste dans l'image
            const img::CropFrame cut{std::max(next.x0, 0.0), std::max(next.y0, 0.0), std::min<double>(next.x1, d.width()), std::min<double>(next.y1, d.height())};
            if ((ratio > 0 || shift) && !(cut == next)) return;
            next = cut;
        }
    } else if (cropPart_ == CropTurn) {
        const img::PointD a{cropPress_.x(), cropPress_.y()}, b{docPos.x(), docPos.y()};
        next = img::turnedCrop(cropStart_, image ? b : a, image ? a : b, shift ? 15 : 0);
        // Tourner l'image ne découvre pas les coins, sauf si le cadre débordait déjà,
        // si le remplissage est prévu ou si Ctrl est enfoncé en cours de geste (#10869).
        if (image && cropDeletes() && !tools_->crop.contentAware && !(mods & Qt::ControlModifier) &&
            img::cropKeptInside(cropStart_, d.width(), d.height()) == cropStart_)
            next = img::cropKeptInside(next, d.width(), d.height());
        whole = false;
    } else {
        // Avec le centrage, les deux bords suivent le pointeur en sens opposés à l'écran.
        // Dans le document, le bord opposé reste fixe, sauf avec Alt.
        const QPointF travel = by * (centered && !alt ? 2 : 1);
        const auto resized = [&](QPointF delta) {
            return img::resizedCrop(cropStart_, cropPart_, delta.x(), delta.y(), ratio, shift, alt);
        };
        next = resized(travel);
        const auto h = next.corner(cropPart_);
        const QPointF handle(h.x, h.y), correction = snapPoint(handle) - handle;
        if (!correction.isNull()) next = resized(travel + correction);
    }
    if (whole) next = {std::round(next.x0), std::round(next.y0), std::round(next.x1), std::round(next.y1), 0};
    if (next.width() < 1 || next.height() < 1) return; // pas de cadre vide
    cropShift_ = cropStartShift_;
    if (image && cropPart_ != CropNew) {
        const QPointF delta = cropCenter(next) - cropCenter(cropStart_);
        cropShift_ -= delta;
        // Sans centrage, la poignée seule se déplace sur l'image, même après une rotation.
        if (cropPart_ < CropMove && !centered) cropShift_ += QTransform().rotate(-next.angle).map(delta);
    }
    crop_ = next;
    cropEdited_ = true;
    update();
    emit cropMoved();
}

// Relâchement : la ligne de redressement incline le cadre, les autres gestes ont déjà posé le leur
void CanvasWidget::endCropDrag()
{
    if (cropPart_ == CropLine) {
        const bool armed = tools_->crop.straighten;
        const QPointF a = fromDoc(cropPress_), b = fromDoc(cropTo_);
        const auto angle = QLineF(a, b).length() >= 3 ? img::levelAngle({cropPress_.x(), cropPress_.y()}, {cropTo_.x(), cropTo_.y()}) : std::nullopt;
        tools_->crop.straighten = false;
        if (angle) {
            img::CropFrame next = cropStart_;
            next.angle = *angle;
            // Avec le bouton, le cadre prend aussi la plus grande place qui tient dans l'image ; Ctrl ne fait que l'incliner
            if (armed) next = img::fittedCrop(cropStart_, session_->doc().width(), session_->doc().height(), *angle).value_or(next);
            setCrop(next, cropStartShift_);
        }
        emit toolOptionsChanged();
    } else if (cropEdited_ && !(cropStartEdited_ && crop_ == cropStart_)) {
        if (cropPart_ == CropNew && !tools_->crop.classic && tools_->crop.autoCenter)
            cropShift_ = toDoc(QRectF(viewRect()).center()) - cropCenter(crop_);
        setCrop(crop_, cropShift_);
    }
    update();
}

void CanvasWidget::setCrop(std::optional<img::CropFrame> frame, QPointF shift, bool fitted)
{
    cropHiddenAt_ = {};
    cropSteps_.resize(cropStep_ + 1);
    cropShift_ = tools_->crop.classic ? QPointF() : shift;
    if (frame) cropSteps_.push_back(CropStep{*frame, cropShift_, fitted});
    else cropSteps_.push_back(std::nullopt);
    ++cropStep_;
    cropEdited_ = frame.has_value();
    if (frame) crop_ = *frame;
    emit transformChanged(); // Annuler et Rétablir changent d'état
    update();
}

bool CanvasWidget::canStepCrop(int delta) const
{
    return tools_->tool == Tool::Crop && (delta < 0 ? cropStep_ > 0 : cropStep_ + 1 < cropSteps_.size());
}

bool CanvasWidget::stepCrop(int delta)
{
    if (!canStepCrop(delta) || drag_ == Drag::Crop) return false;
    cropStep_ += static_cast<size_t>(delta);
    const auto& step = cropSteps_[cropStep_];
    cropEdited_ = step.has_value();
    if (step) crop_ = step->frame;
    cropShift_ = step ? step->shift : QPointF();
    emit transformChanged();
    update();
    return true;
}

void CanvasWidget::takeCropSelection()
{
    if (drag_ != Drag::None || !cropFromSelection()) return;
    tools_->crop.clear();
    setCrop(cropFrame());
}

void CanvasWidget::refitCrop()
{
    if (tools_->tool != Tool::Crop) return;
    cropHiddenAt_ = {};
    const img::Document& d = session_->doc();
    const bool sized = tools_->crop.target(d.resolution).has_value();
    // Le cadre de départ suit seul ; L x H x Résolution en fait un recadrage en attente
    const double ratio = tools_->crop.ratioOf(QSize(d.width(), d.height()), d.resolution);
    if (cropEdited_ || sized || (cropFromSelection() && ratio > 0)) {
        // Un cadre tracé garde sa largeur (PhotoCraft #32932) ; celui d'une sélection, intact, cède la place au plus grand cadre de
        // cette proportion centré dans l'image (PhotoCraft #11011)
        const img::CropFrame from = cropFromSelection() ? img::CropFrame{0, 0, double(d.width()), double(d.height())} : cropFrame();
        const img::CropFrame next = img::cropAtRatio(from, ratio, cropDrawn());
        if (!cropEdited_ || !(next == crop_)) setCrop(next, cropEdited_ ? cropShift_ : QPointF(), !cropDrawn());
    } else emit cropMoved();
    updateCursorShape();
    update();
}

void CanvasWidget::swapCrop()
{
    cropHiddenAt_ = {};
    const QSize size = session_->docRect().size();
    const img::CropFrame turned = cropFrame().swapped();
    tools_->crop.swap(size);
    if (cropEdited_) setCrop(turned, cropShift_, !cropDrawn());
    else emit cropMoved();
    emit toolOptionsChanged();
    update();
}

void CanvasWidget::resetCrop()
{
    tools_->crop.straighten = false;
    cropHiddenAt_ = {};
    if (cropEdited_) setCrop(std::nullopt);
    else emit cropMoved();
    update();
}

static QPoint arrowDelta(const QKeyEvent* e);

// Les flèches fonctionnent dès le cadre de départ. Les lettres ne sont prises que pendant un recadrage.
bool CanvasWidget::cropKey(QKeyEvent* e)
{
    if (tools_->tool == Tool::PerspectiveCrop) return perspectiveKey(e);
    if (drag_ != Drag::None || (e->modifiers() & ~Qt::ShiftModifier)) return false;
    CropSettings& c = tools_->crop;
    const bool shift = e->modifiers() & Qt::ShiftModifier, run = e->type() == QEvent::KeyPress;
    if (const QPoint arrow = arrowDelta(e); !arrow.isNull()) {
        if (run) {
            const QPointF by = nudgeInView(arrow) * (c.classic ? 1 : -1);
            const QPointF was = cropEdited_ ? cropShift_ : QPointF();
            setCrop(cropFrame().moved(by.x(), by.y()), was - by);
        }
        return true;
    }
    if (!cropPending()) return false;
    if (e->key() == Qt::Key_O) {
        if (run && shift && img::cropGuideOrientations(c.guide) > 1) c.orientation = (c.orientation + 1) % 8;
        else if (run && !shift) c.guide = static_cast<img::CropGuide>((static_cast<int>(c.guide) + 1) % 6);
    } else if (shift) {
        return false;
    } else if (e->key() == Qt::Key_H) {
        if (run && !c.classic) c.showCropped = !c.showCropped;
    } else if (e->key() == Qt::Key_P) {
        if (run) {
            c.classic = !c.classic;
            updateCursorShape();
            emit cropMoved();
        }
    } else if (e->key() == Qt::Key_X) {
        if (run) swapCrop();
    } else if (e->key() == Qt::Key_I) {
        if (run) c.frontImage(session_->docRect().size(), session_->doc().resolution), refitCrop();
    } else {
        return false;
    }
    if (run) {
        emit toolOptionsChanged();
        update();
    }
    return true;
}

// Le cadre de départ ne recadre que pour supprimer ce qui dépasse du document (PhotoCraft, default_trim_frame)
bool CanvasWidget::cropTrims() const
{
    if (tools_->tool != Tool::Crop || cropEdited_ || cropHidden() || tools_->crop.straighten || tools_->crop.ratio != CropSettings::Free || !cropDeletes()) return false;
    const img::Document& d = session_->doc();
    if (d.hasSelection()) return false;
    // La barre d'options le demande souvent : les calques ne se relisent qu'une fois le document changé
    // (la révision ne change pas quand Annuler revient à l'état enregistré : l'état d'historique compte aussi)
    const uint64_t state = session_->revision() ^ static_cast<uint64_t>(session_->history().index() + 1) << 40;
    if (std::exchange(cropTrimsAt_, state) == state) return cropTrims_;
    cropTrims_ = std::ranges::any_of(d.layers(), [&](const img::Layer& l) {
        if (!l.hasPixels() || l.text || l.smart || l.shape) return false;
        const img::Rect b = img::contentBounds(l);
        return b.intersected(d.bounds()) != b;
    });
    return cropTrims_;
}

void CanvasWidget::commitCrop()
{
    if (drag_ != Drag::None) return;
    ++cropEnds_; // le prochain cadre est un autre contexte pour la barre des tâches
    if (tools_->tool == Tool::PerspectiveCrop) {
        if (!pquad_) return;
        const QSize size = perspectiveSize();
        if (!img::convexQuadAnyWinding(*pquad_) || size.isEmpty()) {
            QMessageBox box(QMessageBox::Warning, tr("Imagine"),
                            tr("L'outil Recadrage de perspective n'a pas pu être utilisé : le point central est mal placé ou les coins ne sont pas bien choisis."),
                            QMessageBox::Cancel, this);
            box.setObjectName(QStringLiteral("perspectiveInvalidBox"));
            const QAbstractButton* drop = box.addButton(tr("Ne pas recadrer"), QMessageBox::DestructiveRole);
            box.setDefaultButton(QMessageBox::Cancel);
            box.exec();
            if (box.clickedButton() == drop) cancelCrop();
            return;
        }
        const img::Quad q = *pquad_;
        pquad_.reset();
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const img::Quad::value_type center = perspectiveCenter();
        const bool cropped = session_->perspectiveCrop(q, size.width(), size.height(), session_->docColor(toRgba8(tools_->background)), tools_->transformInterpolation(), tools_->perspective.fieldPpi());
        QApplication::restoreOverrideCursor();
        if (pplay_) pplay_->cropped = cropped;
        if (cropped && recorder::on()) {
            QStringList xy;
            for (const auto& p : q) xy << QString::number(p[0], 'g', 10) << QString::number(p[1], 'g', 10);
            for (const double v : center) xy << QString::number(v, 'g', 10);
            recorder::add({.kind = recorder::Kind::PerspectiveCrop, .v = {double(size.width()), double(size.height()), tools_->perspective.fieldPpi()}, .text = xy.join(QLatin1Char(';')).toStdString()});
        }
        update();
        emit transformChanged();
        return;
    }
    if (tools_->tool != Tool::Crop || cropHidden()) return;
    img::CropFrame f = cropFrame();
    if (!cropTurns()) f.angle = 0; // tourné avant le passage en Bitmap, il se redresse (PhotoCraft #17678)
    const img::Document& d = session_->doc();
    if (!cropEdited_ && !d.hasSelection()) {
        if (!cropTrims()) return;
    }
    const auto target = cropFromSelection() ? std::nullopt : tools_->crop.target(d.resolution);
    Session::CropOptions o;
    o.deletePixels = cropDeletes();
    o.fill = session_->docColor(toRgba8(tools_->background));
    o.resample = tools_->imageInterpolation;
    o.contentAware = tools_->crop.contentAware && session_->contentAwareCropRefusal().isEmpty();
    if (target) {
        // Les champs acceptent des mesures que la conversion en pixels peut rendre trop grandes,
        // même pour un entier. Vérifier la taille de sortie avant de la convertir.
        if (!(std::round(target->width) <= 300000 && std::round(target->height) <= 300000)) {
            emit message(tr("La taille demandée dépasse 300000 pixels."));
            return;
        }
        if (target->resolution != 0 && !(target->resolution >= 1 && target->resolution <= 10000)) {
            emit message(tr("La résolution du recadrage doit être comprise entre 1 et 10 000 pixels par pouce."));
            return;
        }
        o.target = QSize(std::max(1, static_cast<int>(std::lround(target->width))), std::max(1, static_cast<int>(std::lround(target->height))));
        o.resolution = target->resolution;
    }
    cropEdited_ = false;
    cropSteps_ = {std::nullopt}, cropStep_ = 0;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool boards = std::ranges::any_of(d.layers(), [](const img::Layer& l) { return l.artboard.has_value(); });
    session_->cropFrame(f, o);
    QApplication::restoreOverrideCursor();
    cropHiddenAt_ = session_->docRect().size();
    recorder::add({.kind = recorder::Kind::Crop, .v = {f.y0, f.x0, f.y1, f.x1, f.angle, double(int(o.deletePixels) + 2 * o.contentAware + 4 * boards)},
                   .text = o.target.isValid() ? QStringLiteral("%1;%2;%3").arg(o.target.width()).arg(o.target.height()).arg(o.resolution).toStdString() : std::string()});
    emit transformChanged();
    update();
}

void CanvasWidget::cancelCrop()
{
    ++cropEnds_;
    cropOutside_.reset();
    cropEdited_ = false;
    cropSteps_ = {std::nullopt}, cropStep_ = 0;
    if (tools_->crop.straighten) {
        tools_->crop.straighten = false;
        emit toolOptionsChanged();
    }
    pquad_.reset();
    pclicks_.clear();
    if (tools_->tool == Tool::Crop) cropHiddenAt_ = session_->docRect().size();
    emit transformChanged();
    updateCursorShape();
    update();
}

// En mode image, on voit aussi les pixels conservés hors du canevas (#16185). Le document
// d'aperçu partage les tuiles des calques et ne fusionne que les bandes visibles à l'extérieur.
void CanvasWidget::paintCropOutside(QPainter& p, const QPolygonF& frame)
{
    const auto& d = session_->doc();
    const QRectF canvas(offset_, QSizeF(d.width() * zoom_, d.height() * zoom_));
    const QRectF visible = viewRotation().inverted().mapRect(QRectF(rect()));
    if (canvas.contains(visible)) return;
    p.save();
    QPainterPath outside;
    outside.addRect(visible);
    outside.addRect(visible.intersected(canvas));
    p.setClipPath(outside, Qt::IntersectClip);
    // L'aire ajoutée montre le fond prévu à la validation, ou le damier de transparence.
    // Avec « Contenu pris en compte » aussi : ses pixels ne se calculent qu'à la validation (PhotoCraft #28488)
    const bool fill = cropDeletes() && d.hasBackground() && d.layer(0).visible;
    p.setBrushOrigin(offset_);
    QPainterPath added;
    added.addPolygon(frame);
    p.fillPath(added, fill ? QBrush(tools_->background) : checkerBrush());

    refreshDisplay();
    if (!cropOutside_) {
        cropOutside_ = std::make_unique<CropOutside>();
        img::Rect area = d.bounds();
        for (const auto& layer : d.layers()) {
            if (!layer.visible || !layer.hasPixels() || layer.background) continue;
            const auto bounds = layer.bounds();
            if (bounds.intersected(d.bounds()) != bounds) area = area.united(img::contentBounds(layer));
        }
        if (area != d.bounds()) {
            auto& cache = *cropOutside_;
            cache.document = d;
            cache.document.setSelection({}); // inutile de redimensionner le masque pour l'aperçu
            img::cropDocument(cache.document, area, false);
            cache.origin = {area.x, area.y};
            cache.tiles.reset(area.w, area.h);
            if (filtered_) cache.tiles.setDisplayFilter(filter_);
        }
    }
    auto& cache = *cropOutside_;
    cache.tiles.setSampled(pixelArt_);
    if (cache.tiles.levels() > 0) {
        const int level = cache.tiles.levelFor(zoom_ * devicePixelRatioF());
        const double scale = zoom_ * (1 << level);
        const QPointF origin = fromDoc(cache.origin);
        // Une tuile peut déborder sur deux bandes. La découpe de chaque bande évite de la peindre deux fois.
        const QRegion bands = QRegion(visible.toAlignedRect()).subtracted(QRegion(canvas.toRect()));
        for (const QRect& band : bands) {
            Frame tiles;
            const double exact = scale * devicePixelRatioF();
            setSampling(tiles, exact);
            appendTiles(tiles, cache.tiles, cache.document, level, scale, origin, band);
            if (tiles.tiles.empty()) continue;
            p.save();
            p.setClipRect(band, Qt::IntersectClip);
            paintTiles(p, tiles);
            p.restore();
        }
    }
    p.restore();
}

// Cadre de recadrage : extérieur masqué, incrustation, bordure et huit poignées ; la ligne de redressement par-dessus.
void CanvasWidget::paintCrop(QPainter& p)
{
    const CropSettings& c = tools_->crop;
    const img::CropFrame f = cropFrame();
    const bool dragging = drag_ == Drag::Crop;
    const double w = f.width() * zoom_, h = f.height() * zoom_;
    p.save();
    const QPointF middle = fromDoc(cropCenter(f));
    QTransform frame; // du cadre droit, en pixels de la vue, à sa place
    frame.translate(middle.x(), middle.y());
    frame.rotate(f.angle);
    frame.translate(-w / 2, -h / 2);
    const QPolygonF quad = frame.map(QPolygonF(QRectF(0, 0, w, h)));
    if (!c.classic && cropEdited_) paintCropOutside(p, quad);
    QPainterPath shade;
    shade.addRect(viewRotation().inverted().mapRect(QRectF(rect())).adjusted(-1, -1, 1, 1));
    shade.addPolygon(quad);
    const bool show = c.classic || c.showCropped;
    QColor cover = show && c.shieldColor.isValid() ? c.shieldColor : pasteboard_;
    if (show) cover.setAlphaF(c.shield ? c.shieldOpacity / 100.0f * (c.autoOpacity && dragging ? 0.5f : 1.0f) : 0.0f);
    p.setRenderHint(QPainter::Antialiasing, f.angle != 0);
    p.fillPath(shade, cover); // pair-impair : tout sauf le cadre
    const bool guides = c.guideShow == CropSettings::ShowAlways || (c.guideShow == CropSettings::ShowAuto && dragging);
    if (guides) {
        p.save();
        p.setTransform(frame, true);
        const auto guide = !c.classic && dragging && cropPart_ == CropTurn ? img::CropGuide::Grid : c.guide;
        p.setRenderHint(QPainter::Antialiasing, (c.classic && f.angle != 0) || (guide != img::CropGuide::Thirds && guide != img::CropGuide::Grid && guide != img::CropGuide::GoldenRatio));
        p.setPen(QPen(QColor(255, 255, 255, 110), 1));
        for (const auto& line : img::cropGuideLines(guide, c.orientation, w, h)) {
            QPolygonF poly;
            for (const img::PointD& q : line) poly << QPointF(q.x * w, q.y * h);
            p.drawPolyline(poly);
        }
        p.restore();
    }
    p.setPen(QPen(Qt::white, 1));
    p.setBrush(Qt::NoBrush);
    p.drawPolygon(frame.map(QPolygonF({{0, 0}, {w, 0}, {w, h}, {0, h}})));
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setBrush(Qt::white);
    p.setPen(QPen(QColor(0, 0, 0, 160), 1));
    for (int i = 0; i < 8; ++i) {
        const img::PointD q = f.corner(i);
        const QPointF v = fromDoc(QPointF(q.x, q.y));
        p.drawRect(QRectF(v.x() - 3.5, v.y() - 3.5, 7, 7));
    }
    if (dragging && cropPart_ == CropLine) {
        p.setRenderHint(QPainter::Antialiasing, true);
        for (const auto& [color, width] : {std::pair{QColor(0, 0, 0, 160), 3}, std::pair{QColor(Qt::white), 1}}) {
            p.setPen(QPen(color, width));
            p.drawLine(fromDoc(cropPress_), fromDoc(cropTo_));
        }
    }
    p.restore();
}

void CanvasWidget::onSizeChanged()
{
    cropOutside_.reset();
    finishPicture();
    pyramid_.dropReady();
    pyramid_.reset(session_->doc().width(), session_->doc().height());
    cropEdited_ = false;
    cropSteps_ = {std::nullopt}, cropStep_ = 0;
    // Le zoom est gardé si le document tient dans la vue ; il y est recentré
    const QSizeF size(session_->doc().width() * zoom_, session_->doc().height() * zoom_);
    if (size.width() <= width() && size.height() <= height()) {
        offset_ = onScreenPixel({(width() - size.width()) / 2, (height() - size.height()) / 2});
        update();
    } else {
        fitToWindow();
    }
    emit zoomChanged(zoom_);
    emit viewChanged();
}

// ---------------------------------------------------------------- transformation manuelle

// Poignées de la boîte : coins et milieux des côtés, depuis le coin supérieur gauche.
QPointF CanvasWidget::boxHandle(const QRectF& b, int i)
{
    switch (i) {
    case 0: return b.topLeft();
    case 1: return {b.center().x(), b.top()};
    case 2: return b.topRight();
    case 3: return {b.right(), b.center().y()};
    case 4: return b.bottomRight();
    case 5: return {b.center().x(), b.bottom()};
    case 6: return b.bottomLeft();
    default: return {b.left(), b.center().y()};
    }
}

namespace {

constexpr double kPi = 3.14159265358979323846;

// Inverse d'une matrice 2 × 2 rangée ligne par ligne, appliquée à v.
QPointF solve(const double m[4], QPointF v)
{
    const double det = m[0] * m[3] - m[1] * m[2];
    if (std::fabs(det) < 1e-12) return {};
    return {(m[3] * v.x() - m[1] * v.y()) / det, (-m[2] * v.x() + m[0] * v.y()) / det};
}

// Une échelle ne s'annule jamais (la transformation resterait inversible).
double safeScale(double v)
{
    return std::fabs(v) < 1e-3 ? (v < 0 ? -1e-3 : 1e-3) : v;
}

} // namespace

std::optional<img::Symmetry> CanvasWidget::activeSymmetry() const { return tools_->ignoreSymmetry ? std::nullopt : session_->symmetry(); }

// Les outils dont la Transformation manuelle des points prend les points choisis (PhotoCraft #16902, #33087, #33464)
static bool transformsPoints(Tool t) { return t == Tool::DirectSelection || t == Tool::AddAnchorPoint || t == Tool::DeleteAnchorPoint; }

bool CanvasWidget::panelPathTarget() const
{
    return !isTransforming() && penSubpath() < 0 && session_->panelPath() >= 0;
}

std::vector<int> CanvasWidget::drawnShapeSubpaths() const
{
    const int work = session_->targetPath();
    const img::Path* p = drawnWork_ && work >= 0 && session_->paths()[static_cast<size_t>(work)].work ? session_->pathAt(work) : nullptr;
    std::vector<int> subs;
    if (p && drawnWork_->second > 0 && *p == drawnWork_->first)
        for (size_t i = drawnWork_->second; i < p->subpaths.size(); ++i) subs.push_back(static_cast<int>(i));
    return subs;
}

bool CanvasWidget::pathTransformTarget() const
{
    if (tools_->tool != Tool::PathSelection && !transformsPoints(tools_->tool)) return false;
    const int active = session_->toolPath();
    if (active == Session::kLayerPath && session_->editsTypePath()) return false; // le tracé d'un texte se transforme avec son calque
    // Le tracé du calque actif se transforme avec le calque, sauf quand des points y sont choisis (#16902)
    const bool points = transformsPoints(tools_->tool) && active == session_->editedPath() && !pathSegment_ && !pathSel_.empty();
    if ((tools_->tool == Tool::AddAnchorPoint || tools_->tool == Tool::DeleteAnchorPoint) && !points) return false; // sans point choisi, leur Ctrl+T vise le calque (PhotoCraft #33087)
    const img::Path* p = active >= 0 || (active == Session::kLayerPath && points) ? session_->pathAt(active) : nullptr;
    return p && showTargetPath_ && p->controlBounds().has_value();
}

std::vector<std::pair<int, int>> CanvasWidget::pathTransformKnots() const
{
    if (!transformsPoints(tools_->tool) || pathSegment_ || !pathTransformTarget() || session_->toolPath() != session_->editedPath()) return {};
    const img::Path* p = currentPath();
    for (const auto& [s, k] : pathSel_)
        if (s < 0 || k < 0 || s >= static_cast<int>(p->subpaths.size()) || k >= static_cast<int>(p->subpaths[static_cast<size_t>(s)].knots.size())) return {};
    return {pathSel_.begin(), pathSel_.end()};
}

std::optional<std::array<double, 4>> CanvasWidget::pathTransformFrame() const
{
    const img::Path* p = session_->pathAt(session_->toolPath());
    const auto knots = pathTransformKnots();
    if (!p || knots.empty()) return p ? p->controlBounds() : std::nullopt;
    const auto cb = img::pickKnots(*p, knots).controlBounds();
    if (cb && (*cb)[2] > (*cb)[0] && (*cb)[3] > (*cb)[1]) return cb;
    // Les points choisis et leurs tangentes ; alignés ou seuls, la boîte entoure leurs composants (PhotoCraft #19684)
    img::Path components;
    size_t end = 0;
    for (const auto& k : knots) {
        if (static_cast<size_t>(k.first) < end) continue;
        const auto [first, last] = p->componentOf(static_cast<size_t>(k.first));
        components.subpaths.insert(components.subpaths.end(), p->subpaths.begin() + static_cast<std::ptrdiff_t>(first), p->subpaths.begin() + static_cast<std::ptrdiff_t>(last));
        end = last;
    }
    return components.controlBounds();
}

bool CanvasWidget::turnPathPoints(img::Turn turn)
{
    if (isTransforming() || pathTransformKnots().empty()) return false;
    const auto frame = pathTransformFrame();
    if (!frame || !beginTransform()) return true;
    // Un composant droit n'est pas élargi au pixel de la boîte : ses points restent sur la droite (PhotoCraft #20496)
    tools_->transform.start(QRectF(QPointF((*frame)[0], (*frame)[1]), QPointF((*frame)[2], (*frame)[3])));
    tools_->transform.preset(turn);
    commitTransform();
    return true;
}

bool CanvasWidget::turnWorkPath(img::Turn turn)
{
    if (isTransforming() || !session_->turnsWorkPath()) return false;
    const auto frame = session_->pathAt(session_->activePath())->controlBounds();
    if (!beginTransform(TransformMode::Free, false, true)) return true;
    tools_->transform.start(QRectF(QPointF((*frame)[0], (*frame)[1]), QPointF((*frame)[2], (*frame)[3])));
    tools_->transform.preset(turn);
    // Le nom de l'étape : Rotation, comme pour un calque ; celui d'une symétrie n'a pas été mesuré
    if (turn != img::Turn::FlipHorizontal && turn != img::Turn::FlipVertical) session_->nameTransform(tr("Rotation"));
    commitTransform();
    return true;
}

img::Path CanvasWidget::pathTransformPreview() const
{
    if (!session_->transformingPath()) return {};
    const auto& knots = session_->transformingKnots();
    img::Path p = session_->pathBeforeTransform();
    if (!knots.empty()) p = img::pickKnots(p, knots);
    const TransformState& t = tools_->transform;
    const double tol = 0.25 / std::max(zoom_, 0.01);
    const auto carried = t.carriedWarp();
    if (t.warp || carried) {
        const img::Warp& w = carried ? *carried : *t.warp;
        img::bendPath(p, [&w](double x, double y) { return w.map(x, y); }, tol);
    } else if (t.quad) {
        if (const auto h = t.homography()) img::bendPath(p, [&h](double x, double y) { return h->apply(x, y); }, tol);
    } else {
        const img::Affine m = t.matrix();
        img::mapPath(p, [&m](double x, double y) { return std::pair{m.a * x + m.c * y + m.tx, m.b * x + m.d * y + m.ty}; });
    }
    if (knots.empty()) return p;
    img::Path whole = session_->pathBeforeTransform();
    img::putKnots(whole, knots, p);
    return whole;
}

bool CanvasWidget::beginTransform(TransformMode mode, bool outline, bool path, std::optional<QRectF> placement, bool keepFilters)
{
    freeWarp_ = false;
    const img::Layer* typed = mode == TransformMode::Warp && !outline && !path && !placement ? session_->doc().activeLayer() : nullptr;
    if (typed && typed->text && (isTransforming() ? session_->transformsType() : !session_->maskTransformTarget() && !pathTransformTarget()) &&
        typed->text->has(img::TextContent::FauxBold)) {
        emit message(tr("Impossible de terminer votre requête, car le calque de texte utilise un style Faux gras."));
        return true;
    }
    // Celui d'un PSD abîmé, sans rien à montrer : ouvert en Arc à 0, la validation le perdrait (PhotoCraft #28577)
    if (typed && typed->text && typed->text->cylindrical() && !(typed->allLocks() & (img::LockAll | img::LockPosition)) &&
        (isTransforming() ? session_->transformsType() : !session_->maskTransformTarget() && !pathTransformTarget()) &&
        !(typed->text->drawsCylinder() && typeWarpBox(*typed->text))) {
        emit message(tr("Déformation impossible : le cylindre de ce texte ne peut pas être modifié. Texte > Déformer le texte peut le remplacer."));
        return true;
    }
    if (isTransforming()) {
        auto& t = tools_->transform;
        if (t.typeWarp && mode != TransformMode::Free) return true; // les commandes du menu gardent la déformation d'un texte
        // Une boîte déjà déplacée s'applique d'abord, puis la déformation s'ouvre sur le texte (PhotoCraft)
        if (mode == TransformMode::Warp && session_->transformsType() && !t.isIdentity()) return commitTransform() && beginTransform(mode);
        if (mode == TransformMode::Warp && session_->transformingStraightSymmetry()) {
            emit message(tr("Une symétrie droite ne peut pas être déformée."));
            return true;
        }
        if (mode == TransformMode::Warp && session_->linkedToBackground()) {
            emit message(tr("Déformation impossible : le calque est lié à l'arrière-plan."));
            return true;
        }
        rememberWarpStep();
        if (mode == TransformMode::Warp ? !openTypeWarp() && !openStoredWarp() && !t.makeWarp() : !t.leaveWarp()) {
            emit message(tr("La boîte est trop déformée pour conserver la grille. Déplacez un coin."));
            return true;
        }
        transformMode_ = mode;
        if (mode == TransformMode::Distort || mode == TransformMode::Perspective) t.makeQuad();
        warpSelected_.clear();
        warpClick_.reset();
        updateCursorShape();
        update();
        emit transformChanged();
        return true;
    }
    if (drag_ != Drag::None || stroke_) return false;
    heldNotice_ = 0; // celui d'une boîte annulée pendant son glissement
    if (polygon_) cancelPolygon();
    // Transformation libre du tracé : la boîte encadre ses ancrages et ses tangentes (un tracé droit garde un pixel)
    if (!placement && !outline && (path || pathTransformTarget())) {
        const int active = path ? session_->targetPath() : session_->toolPath(); // path : la commande du menu
        const img::Path* p = session_->pathAt(active);
        const auto knots = path ? std::vector<std::pair<int, int>>{} : pathTransformKnots();
        const auto cb = !p ? std::nullopt : path ? p->controlBounds() : pathTransformFrame();
        if (!cb || !session_->beginPathTransform(active, knots)) return false;
        transformedPoints_ = std::exchange(pathSel_, {});
        pathSegment_.reset();
        emit pathSelectionChanged();
        tools_->transform.startPath(*cb);
        if (const img::Layer* l = session_->doc().activeLayer(); l && l->artboard) tools_->transform.zero = QPointF(l->artboard->rect.x, l->artboard->rect.y);
    } else {
        const std::optional<QRect> frame = outline ? std::nullopt : session_->loneTextBox();
        const std::optional<QRectF> video = controlsOpen_ && !outline && !placement ? videoControlsFrame() : std::nullopt;
        if (!session_->beginTransform(outline, placement.has_value(), false, !keepFilters && !placement)) return false;
        // Un texte seul : la boîte entoure son cadre ou sa ligne, pas son encre (PhotoCraft)
        tools_->transform.start(placement.value_or(QRectF(frame.value_or(session_->floatingBox()))));
        if (video) {
            tools_->transform.start(*video);
            tools_->transform.content = QRectF(session_->floatingBox());
        }
        if (session_->transformingSmartObject())
            if (const auto b = session_->smartBox(session_->doc().activeOrNone())) tools_->transform.place(b->first, b->second);
    }
    transformMode_ = mode;
    if (mode == TransformMode::Warp && !openTypeWarp() && !openStoredWarp()) tools_->transform.makeWarp();
    else if (mode == TransformMode::Distort || mode == TransformMode::Perspective) tools_->transform.makeQuad();
    cropEdited_ = false;
    warpClick_.reset();
    warpSelected_.clear();
    openWarpSteps();
    updateCursorShape();
    update();
    emit transformChanged();
    return true;
}

bool CanvasWidget::beginSymmetryTransform()
{
    if (isTransforming() || drag_ != Drag::None || stroke_ || !session_->beginSymmetryTransform()) return false;
    tools_->transform.startPath(*session_->pathBeforeTransform().controlBounds());
    transformMode_ = TransformMode::Free;
    cropEdited_ = false;
    warpClick_.reset();
    warpSelected_.clear();
    openWarpSteps();
    updateCursorShape();
    update();
    emit transformChanged();
    return true;
}

bool CanvasWidget::transformDistortsLiveShape() const
{
    if (!isTransforming()) return false;
    const TransformState& t = tools_->transform;
    // Déformation, plusieurs calques, masque, tracé et sélection ne sont pas mesurés : ils s'appliquent comme avant
    if (session_->transformingMany() || session_->transformingSelection() || session_->transformingOutline() || session_->transformingPath() ||
        session_->transformingSymmetry() || session_->maskTransformTarget()) return false;
    if (t.warp || t.held || t.puppet || t.perspective || t.contentAware || !t.quad || t.isIdentity()) return false;
    if (!session_->transformingLiveShape()) return false;
    // La forme ne reste dynamique que pour un parallélogramme exact, quelle que soit la taille de la boîte : seul le
    // bruit des flottants est toléré (PhotoCraft)
    const auto& q = *t.quad;
    const QPointF off = q[0] + q[2] - q[1] - q[3];
    if (std::hypot(off.x(), off.y()) <= 1e-6) return false;
    // Une boîte que la validation refuse (trois coins alignés) ne pose pas une question dont le Oui échouerait
    const auto h = t.homography();
    return h && h->inverted();
}

bool CanvasWidget::applyTransform()
{
    if (liveShapeQuestionOpen()) return false;
    if (transformDistortsLiveShape() && !liveShapeToPathAllowed(tr("Transformation manuelle"))) {
        cancelTransform();
        return false;
    }
    // Un grand document se calcule à part ; une étape qui s'enregistre attend le résultat. Abandonnée, la boîte ou la grille se rouvre telle
    // qu'elle était (PhotoCraft #1015)
    if (!isTransforming() || !session_->transformsApart() || frameTransform_) return commitTransform();
    const TransformState kept = tools_->transform;
    const TransformMode mode = transformMode_;
    const bool freeWarp = freeWarp_, outline = session_->transformingOutline();
    const auto state = [this] { return session_->history().stateId(session_->history().index()); };
    const auto reopen = [=, this] {
        // Une copie ou un fichier importé attend toujours sa boîte
        std::optional<QRectF> placed;
        if (session_->placing() && session_->stagedCopy() == Session::StagedCopy::None) placed = kept.box;
        if (!(kept.puppet ? beginPuppetWarp() : kept.perspective ? beginPerspectiveWarp() : kept.contentAware ? beginContentAwareScale() : beginTransform(mode, outline, false, placed)))
            return session_->finishPlacement(false);
        tools_->transform = kept;
        freeWarp_ = freeWarp;
        if (kept.stored) session_->storedWarp();
        if (kept.puppet) {
            puppetMeshKey_.reset();
            puppetSolver_.reset();
            puppetSolve();
            return puppetRefresh();
        }
        perspectivePreview_ = QImage();
        update();
        emit transformChanged();
    };
    if (recorder::on()) {
        recorder::Held steps;
        if (!commitTransform()) return false;
        if (session_->takeStopped()) {
            steps.drop();
            reopen();
        }
        return true;
    }
    {
        const Session::Later later(session_);
        if (!commitTransform()) return false;
    }
    if (session_->isWholeLate())
        connect(session_, &Session::wholeEnded, this, [=, this, was = state()] {
            session_->finishLate();
            if (state() == was && !isTransforming()) reopen();
        }, static_cast<Qt::ConnectionType>(Qt::QueuedConnection | Qt::SingleShotConnection));
    return true;
}

img::Resample CanvasWidget::transformMethod() const
{
    return img::offeredTransformMethod(session_->doc(), tools_->transform.method);
}

// L'aperçu d'un objet dynamique, redessiné depuis son contenu, ignore l'interpolation que sa barre ne montre pas
// (PhotoCraft #28340) ; les calques de pixels et une boîte de plusieurs calques la suivent
img::Resample CanvasWidget::previewMethod() const
{
    return session_->transformingSmartObject() ? img::Resample::BicubicAutomatic : transformMethod();
}

bool CanvasWidget::commitTransform(const QString& again)
{
    if (liveShapeQuestionOpen()) return false;
    holdEnter = false;
    frameTransform_ = false;
    if (!isTransforming()) return true;
    session_->takeStopped();
    if (drag_ == Drag::Transform) drag_ = Drag::None;
    const bool remembered = !session_->transformingSymmetry(); // « Transformer à nouveau » garde la dernière transformation
    TransformState& t = tools_->transform;
    if (t.held && !t.makeWarp()) {
        emit message(tr("La boîte est trop déformée pour conserver la grille. Déplacez un coin."));
        return false;
    }
    // Un résultat trop grand : la boîte reste, à la taille demandée, pour la corriger
    if (!t.puppet && !t.perspective && !t.contentAware && !t.typeWarp && !(t.warp && t.stored)) {
        const img::Affine m = t.matrix();
        const auto h = t.quad || t.placed ? t.docProjection() : std::optional(img::Homography{{m.a, m.c, m.tx, m.b, m.d, m.ty, 0, 0, 1}});
        if (const QString why = t.warp ? session_->transformTooLarge(*t.warp) : h ? session_->transformTooLarge(*h) : QString(); !why.isEmpty()) {
            emit message(why);
            return false;
        }
    }
    if (t.typeWarp) // un cylindre que le texte ne peut pas porter n'est pas enregistré à plat (PhotoCraft #28577)
        if (const QString why = session_->typeWarpRefusal(t.typeWarpAtRest()); !why.isEmpty()) {
            emit message(why);
            return false;
        }
    // Des points d'une forme dynamique : la même question qu'après un glisser ; Non laisse tout en place (#16902)
    if (session_->transformingPath() && !session_->transformingKnots().empty() && !t.isIdentity() && !liveShapeEditAllowed(tr("Sélection directe"))) {
        cancelTransform();
        return false;
    }
    transformedPoints_.clear();
    if (session_->stagedCopy() == Session::StagedCopy::Via) recorder::command("layer.new.layerViaCopy");
    else if (session_->stagedCopy() == Session::StagedCopy::Duplicate) recorder::add({.kind = recorder::Kind::DuplicateLayer});
    else if (const auto [file, linked] = session_->placedFile(); !file.isEmpty())
        recorder::add({.kind = recorder::Kind::PlaceFile, .v = {double(linked)}, .text = QFileInfo(file).absoluteFilePath().toStdString()});
    // La boîte d'un objet dynamique appliquée sans être touchée ajoute quand même une étape (PhotoCraft #17911) ; pas une
    // image qu'on vient d'importer, qui a déjà la sienne
    const bool smartStep = session_->transformingSmartObject() && !session_->placing() && !t.warp && !t.held && !t.contentAware && t.isIdentity() &&
                           (transformMode_ == TransformMode::Free || transformMode_ == TransformMode::Scale);
    QString label = session_->transformingPath() ? QString() : again; // un tracé garde « Transformer le tracé »
    // La grille ouverte par le bouton de la barre depuis une boîte intacte reste une transformation manuelle, sur un calque de
    // pixels ; Transformation › Déformation garde son nom (PhotoCraft #17579)
    if (label.isEmpty() && std::exchange(freeWarp_, false) && t.warp && session_->transformingPixelLayer()) label = tr("Transformation manuelle");
    const img::Resample method = transformMethod(); // Bilinéaire à la place d'un bicubique grisé en RVB 32 bits
    const int recordedMethod = recorder::Op::MethodShift * (1 + static_cast<int>(method)); // pour l'étape d'une action
    t.active = false;
    t.pendingSplit.reset();
    if (t.puppet) {
        const img::PuppetWarp w = t.puppet->warp;
        const auto opened = std::move(t.puppet->opened);
        t.puppet.reset();
        if (drag_ == Drag::Puppet) drag_ = Drag::None;
        if (opened && opened->first == w && opened->second == method) { // filtre rouvert sans être touché
            session_->endTransform(nullptr, method);
        } else {
            if (!opened && recorder::on() && !w.isIdentity()) recorder::add(img::atn::puppetOp(w, recordedMethod));
            session_->endTransformPuppet(w, method);
        }
        puppetSolver_.reset();
        puppetPreview_ = QImage();
    } else if (t.perspective) {
        const std::vector<img::PerspectivePlane> planes = t.perspective->planes;
        const auto opened = std::move(t.perspective->opened);
        t.perspective.reset();
        if (drag_ == Drag::PerspectiveWarp) drag_ = Drag::None;
        if (opened && opened->first == planes && opened->second == method) {
            session_->endTransform(nullptr, method);
        } else {
            if (!opened && recorder::on() && img::PerspectiveMap::make(planes) && !img::perspectiveIdentity(planes))
                recorder::add(img::atn::planesOp(planes, recordedMethod));
            session_->endTransformPerspective(planes, method);
        }
        perspectivePreview_ = QImage();
    } else if (t.contentAware) {
        const QRect dst = contentAwareTarget();
        const img::Rgba8 bg = session_->docColor(toRgba8(tools_->background));
        session_->endContentAwareScale(dst, static_cast<float>(t.casAmount / 100), t.casProtect, t.casSkin,
                                       bg);
        clearContentAware();
    } else if (t.typeWarp) {
        const img::Warp w = t.typeWarpAtRest();
        const QPointF by = t.typeShift();
        t.warp.reset();
        t.typeWarp = false;
        if (session_->endTransformType(w, int(by.x()), int(by.y())) && recorder::on()) {
            img::Warp still = w;
            still.moved = {0, 0};
            recorder::add(img::atn::warpOp(still, recordedMethod));
            if (!by.isNull()) recorder::add({.kind = recorder::Kind::Transform, .v = {100, 100, 0, by.x(), by.y(), 0}});
        }
    } else if (t.warp && t.stored) {
        // Rouverte sans être touchée, elle ne change rien ; plane, elle est retirée
        if (t.stored->edited || !img::sameWarp(*t.warp, t.stored->opened)) {
            TransformState again = t.overDocument();
            again.warpFromBox();
            again.stored.reset();
            if (recorder::on()) recorder::add(img::atn::warpOp(t.warp->settled(), recordedMethod));
            session_->endTransformStoredWarp(t.warp->settled(), t.stored->overSource);
            if (!again.isIdentity()) tools_->remember(std::move(again));
        } else {
            session_->endTransform(nullptr, method);
        }
    } else if (t.warp) {
        if (!t.isIdentity()) {
            if (session_->transformingPath()) recordPathTransform(std::nullopt, t.warp->settled());
            else if (recorder::on())
                recorder::add(img::atn::warpOp(t.warp->settled(), recordedMethod + (session_->transformingOutline() ? recorder::Op::Outline : 0)));
            session_->endTransformWarp(t.warp->settled(), method, label, tools_->imageInterpolation == img::Resample::Nearest);
            if (remembered) tools_->remember(t.overDocument());
        } else {
            session_->endTransform(nullptr, method);
        }
    } else if (t.quad || t.placed) {
        const auto h = t.docProjection();
        if (h && t.placed && h->m[6] == 0 && h->m[7] == 0 && !t.isIdentity()) { // un objet dynamique : son placement reste affine
            const auto& n = h->m;
            const img::Affine m{n[0], n[3], n[1], n[4], n[2], n[5]};
            recordTransform(*h, method);
            session_->endTransform(&m, method, label);
            if (remembered) tools_->remember(t.overDocument());
        } else if (h && !t.isIdentity()) {
            recordTransform(*h, method);
            session_->endTransformProjective(*h, method, label);
            if (remembered) tools_->remember(t.overDocument());
        } else {
            session_->endTransform(nullptr, method);
        }
    } else {
        const img::Affine m = t.matrix();
        if (!m.isIdentity()) recordTransform({{m.a, m.c, m.tx, m.b, m.d, m.ty, 0, 0, 1}}, method);
        session_->endTransform(&m, method, label);
        if (remembered && !m.isIdentity()) tools_->remember(t);
    }
    const bool waits = session_->isWholeLate() || session_->stopped(); // abandonnée, elle rouvre sa boîte
    if (!waits) session_->finishPlacement(true);
    if (smartStep && !waits) session_->commit(tr("Transformation manuelle"));
    updateCursorShape();
    update();
    emit transformChanged();
    return true;
}

// Transformation dans une action : autour du centre du cadre, pour se rejouer sur un autre calque. Échelle, rotation et
// décalage suivent Photoshop ; le reste garde sa matrice.
void CanvasWidget::recordTransform(const img::Homography& h, img::Resample method) const
{
    if (!recorder::on()) return;
    if (session_->transformingPath()) return recordPathTransform(h, std::nullopt);
    using Op = recorder::Op;
    const QPointF c = QRectF(session_->floatingBox()).center();
    const img::Homography local = img::Homography{{1, 0, -c.x(), 0, 1, -c.y(), 0, 0, 1}} * h * img::Homography{{1, 0, c.x(), 0, 1, c.y(), 0, 0, 1}};
    const double w = local.m[8];
    const auto at = [&](size_t k) { return std::round(local.m[k] / w * 1e9) / 1e9; };
    const int flags = Op::MethodShift * (1 + static_cast<int>(method)) + (session_->transformingOutline() ? Op::Outline : 0);
    const double a = at(0), b = at(3), sx = std::hypot(a, b);
    if (at(6) == 0 && at(7) == 0 && sx > 0 && std::abs(a * at(1) + b * at(4)) < 1e-6 * sx) {
        const auto tidy = [](double v) { return std::round(v * 1e7) / 1e7 + 0.0; };
        const double sy = (a * at(4) - b * at(1)) / sx, angle = tidy(qRadiansToDegrees(std::atan2(b, a)));
        const bool moves = tidy(sx * 100) == 100 && tidy(sy * 100) == 100 && angle == 0;
        recorder::add({.kind = recorder::Kind::Transform, .v = {tidy(sx * 100), tidy(sy * 100), angle, tidy(at(2)), tidy(at(5)), double(moves && at(2) == std::round(at(2)) && at(5) == std::round(at(5)) ? flags % Op::MethodShift : flags)}});
        return;
    }
    QStringList m;
    for (size_t k = 0; k < 9; ++k) m << QString::number(at(k), 'g', 17);
    recorder::add({.kind = recorder::Kind::Distort, .v = {double(flags)}, .text = m.join(QLatin1Char(';')).toStdString()});
}

// Un tracé se transforme en pixels du document, par son nom (PhotoCraft, path.transform)
void CanvasWidget::recordPathTransform(const std::optional<img::Homography>& h, const std::optional<img::Warp>& warp) const
{
    if (!recorder::on()) return;
    const int index = session_->transformingPathIndex();
    img::atn::PathTransform t{.target = recorder::Op::LayerPath, .name = {}, .knots = session_->transformingKnots(), .matrix = h, .warp = warp};
    if (index >= 0) {
        const img::NamedPath& p = session_->paths()[static_cast<size_t>(index)];
        t.target = p.work ? recorder::Op::WorkPath : recorder::Op::SavedPath;
        if (!p.work) t.name = p.name;
    } else if (session_->transformingSymmetry()) t.target = recorder::Op::SymmetryAxes;
    recorder::add(img::atn::pathTransformOp(t));
}

void CanvasWidget::cancelTransform()
{
    if (liveShapeQuestionOpen()) return;
    holdEnter = false;
    frameTransform_ = false;
    if (!isTransforming()) return;
    if (drag_ == Drag::Transform || drag_ == Drag::Puppet || drag_ == Drag::PerspectiveWarp) drag_ = Drag::None;
    tools_->transform.active = false;
    tools_->transform.puppet.reset();
    tools_->transform.perspective.reset();
    perspectivePreview_ = QImage();
    puppetSolver_.reset();
    puppetPreview_ = QImage();
    clearContentAware();
    session_->endTransform(nullptr, tools_->transform.method);
    session_->finishPlacement(false);
    if (!transformedPoints_.empty()) {
        pathSel_ = std::exchange(transformedPoints_, {}); // rien n'a bougé : les points restent choisis
        emit pathSelectionChanged();
    }
    updateCursorShape();
    update();
    emit transformCancelled();
    emit transformChanged();
}

bool CanvasWidget::beginContentAwareScale()
{
    if (isTransforming() || !beginTransform(TransformMode::Scale, false, false, {}, true)) return false;
    tools_->transform.start(QRectF(session_->floatingRect())); // le calcul prend le contenu choisi, pas toute la sélection
    tools_->transform.contentAware = true;
    tools_->transform.casLink = true;
    const auto& last = tools_->contentScale;
    tools_->transform.casAmount = last.amount;
    tools_->transform.casSkin = last.skin;
    tools_->transform.casProtect = -1;
    const auto& channels = session_->doc().channels;
    for (size_t k = 0; k < channels.size() && !last.protect.isEmpty(); ++k)
        if (QString::fromStdString(channels[k].name) == last.protect) {
            tools_->transform.casProtect = static_cast<int>(k);
            break;
        }
    clearContentAware();
    openWarpSteps();
    emit transformChanged();
    return true;
}

bool CanvasWidget::repeatTurn()
{
    const auto turn = tools_->turnFor(session_, session_->docRect().size());
    if (!turn) return false;
    const auto boxed = tools_->lastTransform;
    auto turns = tools_->lastTurns;
    const bool done = repeatTransform(turn->state, true);
    tools_->lastTransform = boxed; // rejouée, la rotation reste la dernière, pour les mêmes documents
    turns.push_back({turn->state, session_, turn->canvas});
    tools_->lastTurns = std::move(turns);
    return done;
}

bool CanvasWidget::repeatTransform(const TransformState& last, bool samePoint)
{
    if (isTransforming()) return false;
    // Avec l'arrière-plan, choisi ou lié, tous les calques bougent entiers et la sélection disparaît (PhotoCraft #28318)
    const bool withBackground = !pathTransformTarget() && session_->againTakesBackground();
    if (withBackground) {
        if (drag_ != Drag::None || stroke_ || !session_->beginTransformWithBackground()) return false;
        tools_->transform.start(QRectF(session_->floatingBox()));
        transformMode_ = TransformMode::Free;
        cropEdited_ = false;
        warpClick_.reset();
        warpSelected_.clear();
    } else if (!beginTransform(TransformMode::Free, false, false, {}, true)) {
        return false;
    }
    TransformState& t = tools_->transform;
    if (t.placed) t.start(t.placed->frame); // sur la boîte droite, comme la transformation retenue
    const auto barMethod = std::pair{t.method, t.methodPicked}; // le choix de la barre reste celui de la prochaine boîte
    // Mêmes échelles, angle et inclinaisons, autour du même point de la grille dans la nouvelle boîte ; posé ailleurs, le
    // point garde sa place dans l'image, pour répéter une rotation autour de lui (Photoshop)
    if (const int at = samePoint ? -1 : last.ref ? last.anchor() : 4; at >= 0) t.ref = t.anchorPoint(at);
    else t.ref = last.ref;
    const QPointF shift = t.reference() - last.reference();
    t.x = last.x + shift.x();
    t.y = last.y + shift.y();
    t.scaleX = last.scaleX;
    t.scaleY = last.scaleY;
    t.angle = last.angle;
    t.skewX = last.skewX;
    if (last.warp) { // déformation : la même grille, déplacée avec le nouveau contenu
        const QPointF d = shift;
        img::Warp w = *last.warp;
        w.bounds = {w.bounds[0] + d.x(), w.bounds[1] + d.y(), w.bounds[2] + d.x(), w.bounds[3] + d.y()};
        if (w.mesh)
            for (img::P2& p : w.mesh->points) p[0] += d.x(), p[1] += d.y();
        if (w.values.size() == 7) w.values[0] += d.x(), w.values[2] += d.x(), w.values[1] += d.y(), w.values[3] += d.y(); // cylindre
        t.warp = std::move(w);
    }
    if (last.quad) { // coins libres : la même forme, déplacée avec le nouveau contenu
        t.quad = last.quad;
        for (QPointF& c : *t.quad) c += shift;
    }
    t.skewY = last.skewY;
    t.kept = last.kept;
    t.method = last.method;
    commitTransform(tr("Répéter la transformation")); // comme l'historique de Photoshop (PhotoCraft #17860)
    std::tie(t.method, t.methodPicked) = barMethod;
    return true;
}

// Le point de référence montré, sous le pointeur
bool CanvasWidget::pivotShownAt(QPointF pos) const
{
    return tools_->showReferencePoint && QLineF(pos, fromDoc(tools_->transform.pivot())).length() <= kHandle;
}

// Le point de référence sous le pointeur : attiré par les neuf points de la boîte, par rien d'autre (PhotoCraft)
void CanvasWidget::dragPivot(QPointF mouse)
{
    constexpr double snap = 7; // pixels de la vue
    TransformState t = transformStart_;
    const QPointF to = mouse - pivotGrab_;
    double best = snap / zoom_;
    int place = -1;
    for (int i = 0; i < 9; ++i)
        if (const double d = QLineF(t.map(t.anchorPoint(i)), to).length(); d <= best) best = d, place = i;
    if (place >= 0) t.setReference(t.anchorPoint(place));
    else t.setPivot(to);
    tools_->transform = t;
    update();
    emit transformChanged();
}

// À 200 points d'écran au plus du rectangle droit autour de la boîte
bool CanvasWidget::nearTransform(QPointF pos) const
{
    const TransformState& t = tools_->transform;
    QPolygonF quad;
    for (const QPointF& c : {t.box.topLeft(), t.box.topRight(), t.box.bottomRight(), t.box.bottomLeft()}) quad << fromDoc(t.map(c));
    return quad.boundingRect().adjusted(-200, -200, 200, 200).contains(pos);
}

// Seule la distance à la boîte décide pour des calques, dans un document qui ne montre pas de plan de travail
bool CanvasWidget::transformDistanceDecides() const
{
    const Session* s = session_;
    if (s->transformingOutline() || s->transformingPath() || s->transformingSymmetry() || s->maskTransformTarget() || s->alphaTarget() >= 0 || s->inQuickMask()) return false;
    return std::ranges::none_of(s->doc().layers(), [](const img::Layer& l) { return l.artboard && l.visible; });
}

// Un clic hors de la boîte valide sur la table de montage (avec des plans de travail : hors du rectangle qui les entoure tous,
// #17019) et sur les pixels d'un autre calque de premier niveau, l'arrière-plan excepté ; il ne choisit pas ce calque, un
// second clic le fera (PhotoCraft #11100, #8208)
bool CanvasWidget::clickAppliesTransform(QPointF docPos) const
{
    const img::Document& doc = session_->doc();
    const QPoint p(int(std::floor(docPos.x())), int(std::floor(docPos.y())));
    QRect boards;
    for (const img::Layer& l : doc.layers())
        if (l.artboard && l.visible) boards = boards.united(QRect(l.artboard->rect.x, l.artboard->rect.y, l.artboard->rect.w, l.artboard->rect.h));
    if (!boards.isEmpty()) return !boards.contains(p);
    if (!session_->docRect().contains(p)) return true;
    if (!transformDistanceDecides() || session_->activeLayerOnly()) return false;
    const std::vector<int> moved = session_->movedBlocks();
    for (int i = doc.layerCount() - 1; i >= 0; --i) {
        if (std::ranges::any_of(moved, [&](int b) { return i <= b && i >= doc.subtreeStart(b); }) || !session_->hitsLayer(i, p, Session::LayerPick::Unlocked)) continue;
        return !doc.layer(i).background && doc.parentOf(i) < 0;
    }
    return false;
}

int CanvasWidget::transformPartAt(QPointF pos, Qt::KeyboardModifiers mods) const
{
    const TransformState& t = tools_->transform;
    if (t.warp) return warpPartAt(pos);
    // Le point de référence cède la place à une poignée aussi proche. Caché, il n'est pas saisi ; Alt le pose n'importe
    // où ailleurs que sur une poignée (PhotoCraft)
    const double reach = pivotShownAt(pos) ? QLineF(pos, fromDoc(t.pivot())).length() : -1;
    // Transformation manuelle d'une boîte rectangulaire, même tournée, de plus de 47 pixels, à l'échelle d'écran 100 % : un côté se
    // tire de 1 à 12 pixels hors de sa ligne, une poignée à 11 pixels, la rotation commence à 13 (PhotoCraft #28327, #28328). Rien
    // ailleurs : les poignées seules
    const auto band = [&]() -> std::optional<int> {
        if (transformMode_ != TransformMode::Free || t.warp || t.contentAware || frameTransform_ || !viewRotation().isIdentity() ||
            std::abs(devicePixelRatioF() - 1) >= 1e-3) return std::nullopt;
        const QPointF a = fromDoc(t.map(boxHandle(t.box, 0))), b = fromDoc(t.map(boxHandle(t.box, 2))), c = fromDoc(t.map(boxHandle(t.box, 4))),
                      d = fromDoc(t.map(boxHandle(t.box, 6)));
        const QPointF along = b - a, down = d - a, off = a + along + down - c;
        const double w = std::hypot(along.x(), along.y()), h = std::hypot(down.x(), down.y());
        if (w <= 47 || h <= 47 || std::hypot(off.x(), off.y()) > 1e-3 || std::abs(QPointF::dotProduct(along, down)) > 1e-6 * w * h) return std::nullopt;
        const double x = QPointF::dotProduct(pos - a, along) / w, y = QPointF::dotProduct(pos - a, down) / h;
        const double dx = std::max(-x, x - w), dy = std::max(-y, y - h); // hors de la boîte, dans chacun de ses axes
        const auto around = [&](double px, double py) { return std::max(std::abs(x - px), std::abs(y - py)) <= 11; };
        const QPointF handles[8] = {{0, 0}, {w / 2, 0}, {w, 0}, {w, h / 2}, {w, h}, {w / 2, h}, {0, h}, {0, h / 2}};
        for (int i = 0; i < 8; i += 2)
            if (around(handles[i].x(), handles[i].y())) return i;
        if (dx <= .5 && dy <= .5) {
            for (int i = 1; i < 8; i += 2)
                if (around(handles[i].x(), handles[i].y())) return i;
            return int(TransformMove);
        }
        if (std::max(dx, dy) > 12.5) return int(TransformRotate);
        return dy >= dx ? (y < 0 ? 1 : 5) : x < 0 ? 7 : 3;
    };
    if (const auto part = band()) {
        const bool handle = *part < 8;
        if (handle && (reach < 0 || QLineF(pos, fromDoc(t.map(boxHandle(t.box, *part)))).length() <= reach)) return *part;
        if (reach >= 0) return TransformPivot;
        return !handle && (mods & Qt::AltModifier) && !(mods & Qt::ControlModifier) ? int(TransformPivot) : *part;
    }
    QPolygonF quad;
    // Le point de référence caché, le centre d'une boîte plus petite que deux poignées la déplace (PhotoCraft #11247)
    const double centre = tools_->showReferencePoint ? -1 : QLineF(pos, fromDoc(t.map(t.box.center()))).length();
    const double nearest = reach >= 0 ? reach : centre >= 0 && centre < kHandle ? centre : -1;
    for (int i = 0; i < 8; ++i) {
        const QPointF h = fromDoc(t.map(boxHandle(t.box, i)));
        if (std::abs(pos.x() - h.x()) <= kHandle && std::abs(pos.y() - h.y()) <= kHandle && (nearest < 0 || QLineF(pos, h).length() <= nearest)) return i;
        if (i % 2 == 0) quad << h;
    }
    if (reach >= 0) return TransformPivot;
    const bool inside = quad.containsPoint(pos, Qt::OddEvenFill);
    if ((mods & Qt::AltModifier) && !(mods & Qt::ControlModifier) && (inside || transformMode_ != TransformMode::Scale)) return TransformPivot;
    return quad.containsPoint(pos, Qt::OddEvenFill) ? TransformMove : TransformRotate;
}

// Un coin déplacé de Torsion ou de Perspective s'arrête juste avant que la boîte se replie sur elle-même : l'image n'aurait plus de
// projection. Une boîte déjà repliée reste libre (PhotoCraft #1323, #10085)
static std::array<QPointF, 4> keepConvex(const std::array<QPointF, 4>& from, const std::array<QPointF, 4>& to)
{
    const auto turns = [](const std::array<QPointF, 4>& q) {
        std::array<double, 4> t;
        for (size_t k = 0; k < 4; ++k) {
            const QPointF a = q[(k + 1) % 4] - q[k], b = q[(k + 2) % 4] - q[(k + 1) % 4];
            t[k] = a.x() * b.y() - a.y() * b.x();
        }
        return t;
    };
    const auto start = turns(from);
    const double sign = start[0] < 0 ? -1 : 1;
    double least = std::numeric_limits<double>::infinity();
    for (const double t : start) least = std::min(least, std::abs(t) * 1e-3);
    const auto convex = [&](const std::array<QPointF, 4>& q, double over) { return std::ranges::all_of(turns(q), [&](double t) { return t * sign > over; }); };
    if (!(std::isfinite(least) && least > 0 && convex(from, 0)) || convex(to, least)) return to;
    const auto part = [&](double t) {
        std::array<QPointF, 4> q;
        for (size_t k = 0; k < 4; ++k) q[k] = from[k] + (to[k] - from[k]) * t;
        return q;
    };
    double lo = 0, hi = 1;
    for (int i = 0; i < 40; ++i) (convex(part((lo + hi) / 2), least) ? lo : hi) = (lo + hi) / 2;
    return part(lo);
}

// Mise à l'échelle d'une boîte déformée, dans son propre repère : le carré unité à travers sa projection. Un coin suit la diagonale
// montrée, un côté emporte l'autre axe ; stretch règle chaque axe à part. pivot : autour du point de référence (PhotoCraft #11096)
static std::optional<std::array<QPointF, 4>> scaledQuad(const std::array<QPointF, 4>& q0, int part, QPointF shift, bool stretch, std::optional<QPointF> pivot)
{
    const auto h = img::Homography::rectToQuad({0, 0, 1, 1}, {{{q0[0].x(), q0[0].y()}, {q0[1].x(), q0[1].y()}, {q0[2].x(), q0[2].y()}, {q0[3].x(), q0[3].y()}}});
    const auto inverse = h ? h->inverted() : std::nullopt;
    if (!inverse) return std::nullopt;
    const auto at = [&h](double u, double v) { const auto [x, y] = h->apply(u, v); return QPointF(x, y); };
    const auto of = [&inverse](QPointF p) { const auto [u, v] = inverse->apply(p.x(), p.y()); return QPointF(u, v); };
    static constexpr double hu[8] = {0, .5, 1, 1, 1, .5, 0, 0}, hv[8] = {0, 0, 0, .5, 1, 1, 1, .5};
    const bool corner = part % 2 == 0, across = corner || part == 3 || part == 7, down = corner || !across;
    const QPointF mouse = at(hu[part], hv[part]) + shift, m = of(mouse), c = pivot ? of(*pivot) : QPointF(1 - hu[part], 1 - hv[part]);
    double au = across ? c.x() : .5, av = down ? c.y() : .5, ku = 1, kv = 1;
    if (across && std::abs(hu[part] - au) > 1e-9) ku = (m.x() - au) / (hu[part] - au);
    if (down && std::abs(hv[part] - av) > 1e-9) kv = (m.y() - av) / (hv[part] - av);
    if (!stretch && corner) {
        const QPointF a = at(au, av), d = at(hu[part], hv[part]) - a;
        const double length = QPointF::dotProduct(d, d);
        double k = 1;
        if (length > 1e-12) {
            const QPointF q = of(a + d * (QPointF::dotProduct(mouse - a, d) / length));
            k = std::abs(hu[part] - au) >= std::abs(hv[part] - av) ? (q.x() - au) / (hu[part] - au) : (q.y() - av) / (hv[part] - av);
        }
        ku = kv = k;
    } else if (!stretch) {
        if (across) kv = std::abs(ku), av = pivot ? c.y() : .5;
        else ku = std::abs(kv), au = pivot ? c.x() : .5;
    }
    if (!std::isfinite(ku) || !std::isfinite(kv)) return std::nullopt;
    ku = safeScale(ku), kv = safeScale(kv);
    const double u0 = au - au * ku, v0 = av - av * kv, u1 = au + (1 - au) * ku, v1 = av + (1 - av) * kv;
    // Au-delà de l'horizon de la boîte, ses coins n'ont plus de place
    for (const auto& [u, v] : {std::pair{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}})
        if (!((h->m[6] * u + h->m[7] * v + h->m[8]) * h->m[8] > 1e-9)) return std::nullopt;
    return std::array<QPointF, 4>{at(u0, v0), at(u1, v0), at(u1, v1), at(u0, v1)};
}

void CanvasWidget::dragTransform(QPointF mouse, Qt::KeyboardModifiers mods)
{
    if (transformStart_.warp) {
        dragWarp(mouse);
        return;
    }
    mouse += transformGrab_;
    if (transformPart_ == TransformPivot) {
        dragPivot(mouse);
        return;
    }
    TransformState t = transformStart_;
    // En Homothétie, Ctrl ne déforme pas : la poignée met à l'échelle
    const bool shift = mods & Qt::ShiftModifier, alt = mods & Qt::AltModifier, ctrl = (mods & Qt::ControlModifier) && transformMode_ != TransformMode::Scale;
    int part = transformPart_;
    // Coins libres : Torsion, Perspective, ou Ctrl sur un coin (Ctrl + Alt + Maj : perspective), comme Photoshop
    const bool perspective = transformMode_ == TransformMode::Perspective || (part < 8 && part % 2 == 0 && ctrl && alt && shift);
    const bool text = session_->transformingText(); // un texte ne se tord pas
    // Inclinaison et Torsion : un glisser à côté de la boîte ne la tourne pas (PhotoCraft #3437, #10085)
    if ((transformMode_ == TransformMode::Skew || transformMode_ == TransformMode::Distort) && !t.contentAware && part == TransformRotate) return;
    // Inclinaison : un coin glisse seul le long de celui de ses deux bords que suit le glisser, un côté le long de lui-même ; Alt
    // déplace l'opposé dans l'autre sens. Un texte garde ses côtés parallèles : le bord du coin glisse en entier (PhotoCraft #3437)
    if (transformMode_ == TransformMode::Skew && !t.contentAware && part < 8) {
        TransformState from = t;
        from.makeQuad();
        const std::array<QPointF, 4>& q0 = *from.quad;
        const auto along = [d = mouse - pressDoc_](QPointF edge) {
            const double l = QPointF::dotProduct(edge, edge);
            return l > 1e-12 ? edge * (QPointF::dotProduct(d, edge) / l) : QPointF();
        };
        const bool corner = part % 2 == 0;
        const size_t k = static_cast<size_t>(part / 2); // le coin, ou le premier du côté
        QPointF m = along(q0[(k + 1) % 4] - q0[k]);
        if (corner) {
            const size_t level = k ^ 1; // son voisin du haut ou du bas ; l'autre est 3 - k
            const QPointF h = along(q0[k] - q0[level]), v = along(q0[k] - q0[3 - k]);
            const bool flat = std::hypot(h.x(), h.y()) >= std::hypot(v.x(), v.y());
            m = flat ? h : v;
            if (text) part = flat ? (k < 2 ? 1 : 5) : (k == 1 || k == 2 ? 3 : 7);
        }
        if (text || (!corner && !t.quad)) {
            mouse = transformStart_.map(boxHandle(t.box, part)) + m; // l'inclinaison de la boîte, plus bas
        } else {
            t.makeQuad();
            auto& q = *t.quad;
            q[k] += m;
            if (alt) q[(k + 2) % 4] -= m;
            if (!corner) {
                q[(k + 1) % 4] += m;
                if (alt) q[(k + 3) % 4] -= m;
            } else {
                q = keepConvex(q0, q);
            }
            tools_->transform = t;
            update();
            emit transformChanged();
            return;
        }
    }
    // Ctrl sur un coin incline alors la boîte : le bord du haut ou du bas suit le pointeur en entier (PhotoCraft #25351)
    if (text && ctrl && !t.contentAware && part < 8 && part % 2 == 0 && transformMode_ != TransformMode::Rotate) {
        const int side = part < 4 ? 1 : 5;
        mouse = transformStart_.map(boxHandle(t.box, side)) + mouse - pressDoc_;
        part = side;
    }
    if (transformMode_ == TransformMode::Rotate && part < 8) part = TransformRotate; // Rotation : toutes les poignées tournent
    if (transformMode_ == TransformMode::Scale && part == TransformRotate) return;  // Homothétie : pas de rotation
    if (!text && !t.contentAware && (t.quad || transformMode_ == TransformMode::Distort || perspective || (part < 8 && part % 2 == 0 && ctrl))) {
        t.makeQuad();
        auto& q = *t.quad;
        const std::array<QPointF, 4> q0 = q;
        const QPointF d = mouse - pressDoc_;
        const bool named = transformMode_ == TransformMode::Distort;
        if (part == TransformMove) {
            const QPointF m = snapTransformMove(d, mods);
            for (QPointF& c : q) c += m;
        } else if (part == TransformRotate) {
            const QPointF c = transformStart_.pivot(), a = pressDoc_ - c, b = mouse - c;
            double angle = (std::atan2(b.y(), b.x()) - std::atan2(a.y(), a.x())) * 180 / kPi;
            if (shift) angle = std::round(angle / 15) * 15;
            const QTransform r = QTransform().translate(c.x(), c.y()).rotate(angle).translate(-c.x(), -c.y());
            for (QPointF& p : q) p = r.map(p);
        } else if (!named && !perspective && !ctrl) {
            // Une poignée sans touche met à l'échelle la boîte déformée, comme toute autre (PhotoCraft #11096)
            if (const auto scaled = scaledQuad(q0, part, d, t.linked() == shift, alt ? std::optional(transformStart_.pivot()) : std::nullopt)) q = *scaled;
            else return;
        } else if (part % 2 == 0) {
            const size_t k = static_cast<size_t>(part / 2); // 0 haut gauche, 1 haut droit, 2 bas droit, 3 bas gauche
            if (perspective) {
                // Le coin voisin du même côté bouge en miroir : le long du bord horizontal ou vertical
                static constexpr size_t horizontal[4] = {1, 0, 3, 2}, vertical[4] = {3, 2, 1, 0};
                if (std::abs(d.x()) >= std::abs(d.y())) {
                    q[k].rx() += d.x();
                    q[horizontal[k]].rx() -= d.x();
                } else {
                    q[k].ry() += d.y();
                    q[vertical[k]].ry() -= d.y();
                }
            } else {
                q[k] += d;
                // Torsion : le coin seul se pose sur les repères ; Ctrl en transformation libre, sur toutes les cibles (PhotoCraft #3928)
                if (named != ctrl && transformMode_ != TransformMode::Skew) {
                    const int kinds = named ? SnapGuides : SnapAll;
                    const QPointF at = q[k];
                    if (const auto x = snapValue(at.x(), true, kinds, {{at.y(), at.y()}})) q[k].setX(*x);
                    if (const auto y = snapValue(at.y(), false, kinds, {{at.x(), at.x()}})) q[k].setY(*y);
                }
            }
            q = keepConvex(q0, q);
        } else {
            // Milieu d'un côté : ses deux coins se déplacent ensemble. En Perspective, ou avec Ctrl et Maj, le long du côté seulement ;
            // Ctrl et Alt déplacent le côté opposé dans l'autre sens (PhotoCraft #10085)
            const size_t a = static_cast<size_t>(part / 2), b = (a + 1) % 4;
            QPointF m = d;
            if (perspective || (!named && shift)) {
                const QPointF e = q0[b] - q0[a];
                const double length = QPointF::dotProduct(e, e);
                m = length > 1e-12 ? e * (QPointF::dotProduct(d, e) / length) : QPointF();
            }
            q[a] += m;
            q[b] += m;
            if (!named && !perspective && alt) q[(a + 2) % 4] -= m, q[(a + 3) % 4] -= m;
            if (named || perspective) q = keepConvex(q0, q);
        }
        setDraggedTransform(t);
        transformAlignmentGuides(mods, part < 8 ? tools_->transform.map(boxHandle(t.box, part)) : QPointF());
        return;
    }

    if (part == TransformMove) {
        const QPointF d = snapTransformMove(mouse - pressDoc_, mods); // Maj : horizontal ou vertical
        t.x += d.x();
        t.y += d.y();
    } else if (part == TransformRotate) {
        // Autour du point de référence ; Maj : par pas de 15° depuis l'angle du départ (PhotoCraft #11099)
        const QPointF c(t.x, t.y), a = pressDoc_ - c, b = mouse - c;
        double turn = std::remainder((std::atan2(b.y(), b.x()) - std::atan2(a.y(), a.x())) * 180 / kPi, 360.0);
        if (shift) turn = std::round(turn / 15) * 15;
        t.angle = std::remainder(t.angle + turn, 360.0);
        if (t.angle == -180) t.angle = 180;
    } else {
        const bool corner = part % 2 == 0;
        // Ctrl sur le milieu d'un côté (ou mode Inclinaison) : inclinaison ; sinon mise à l'échelle.
        // Le point fixe est la poignée opposée, ou le point de référence avec Alt.
        const bool skew = !corner && !t.contentAware && (ctrl || transformMode_ == TransformMode::Skew);
        const QPointF h = boxHandle(t.box, part), f = alt ? t.reference() : boxHandle(t.box, (part + 4) % 8);
        const QPointF fixed = transformStart_.map(f), dh = h - f;
        if (!skew && transformSnaps(mods)) {
            const bool free = corner && t.linked() == shift;
            const QPointF path = transformStart_.map(h) - fixed;
            if (std::hypot(path.x(), path.y()) > 1e-6) mouse = snapTransformHandle(mouse, fixed, free ? QPointF() : path, !corner);
        }
        if (skew && shift && transformMode_ != TransformMode::Skew) { // Ctrl et Maj : le long du côté seulement
            const QPointF e = transformStart_.map(boxHandle(t.box, (part + 1) % 8)) - transformStart_.map(boxHandle(t.box, part - 1));
            const double length = QPointF::dotProduct(e, e);
            mouse = transformStart_.map(h) + (length > 1e-12 ? e * (QPointF::dotProduct(mouse - pressDoc_, e) / length) : QPointF());
        }
        if (skew) {
            TransformState r = t; // rotation seule
            r.skewX = r.skewY = 0;
            double rot[4];
            r.linear(rot, false);
            const QPointF u = solve(rot, mouse - fixed);
            constexpr double maxSkew = 80;
            if (part == 1 || part == 5) {
                if (std::fabs(dh.y()) > 1e-9 && std::fabs(u.y()) > 1e-9) {
                    t.scaleY = safeScale(u.y() / dh.y());
                    t.skewX = std::clamp(std::atan(u.x() / u.y()) * 180 / kPi, -maxSkew, maxSkew);
                }
            } else if (std::fabs(dh.x()) > 1e-9 && std::fabs(u.x()) > 1e-9) {
                t.scaleX = safeScale(u.x() / dh.x());
                t.skewY = std::clamp(std::atan(u.y() / u.x()) * 180 / kPi, -maxSkew, maxSkew);
            }
        } else {
            double rk[4];
            t.linear(rk, false);
            const QPointF u = solve(rk, mouse - fixed); // déplacement voulu, avant rotation et inclinaison
            // Un point de référence aligné sur le coin ne laisse qu'un axe à l'échelle
            if (corner && (std::fabs(dh.x()) > 1e-9 || std::fabs(dh.y()) > 1e-9)) {
                if (t.linked() != shift) { // proportions conservées (Maj inverse le réglage du bouton lien)
                    const QPointF w(t.scaleX * dh.x(), t.scaleY * dh.y());
                    const double k = (u.x() * w.x() + u.y() * w.y()) / (w.x() * w.x() + w.y() * w.y());
                    t.scaleX = safeScale(k * t.scaleX);
                    t.scaleY = safeScale(k * t.scaleY);
                } else {
                    if (std::fabs(dh.x()) > 1e-9) t.scaleX = safeScale(u.x() / dh.x());
                    if (std::fabs(dh.y()) > 1e-9) t.scaleY = safeScale(u.y() / dh.y());
                }
            } else if (!corner) {
                // Un côté emporte l'autre axe dans la même proportion, sauf avec Maj ou sans le lien (PhotoCraft #1873, #4174)
                const bool vertical = part == 1 || part == 5, stretch = t.linked() == shift;
                double &own = vertical ? t.scaleY : t.scaleX, &other = vertical ? t.scaleX : t.scaleY;
                const double was = own, reach = vertical ? dh.y() : dh.x();
                if (std::fabs(reach) > 1e-9) own = safeScale((vertical ? u.y() : u.x()) / reach);
                if (!stretch && std::fabs(was) > 1e-9) other = safeScale(other * std::fabs(own / was));
            }
        }
        // Le point fixe reste où il était
        double m[4];
        t.linear(m, true);
        const QPointF v = f - t.reference();
        t.x = fixed.x() - (m[0] * v.x() + m[1] * v.y());
        t.y = fixed.y() - (m[2] * v.x() + m[3] * v.y());
    }
    setDraggedTransform(t);
    transformAlignmentGuides(mods, part < 8 ? tools_->transform.map(boxHandle(t.box, part)) : QPointF());
}

// ---------------------------------------------------------------- Déformation

// Partie de la grille sous le pointeur : un point d'ancrage ou une poignée (grille personnalisée), la poignée
// d'inflexion (style), l'intérieur de la surface ou l'extérieur.
int CanvasWidget::warpPartAt(QPointF pos) const
{
    if (tools_->transform.typeStyle()) return TransformRotate;
    const img::Warp& w = *tools_->transform.warp;
    const auto near = [&](img::P2 p) {
        const QPointF h = fromDoc(QPointF(p[0], p[1]));
        return std::abs(pos.x() - h.x()) <= kHandle && std::abs(pos.y() - h.y()) <= kHandle;
    };
    const img::BezierMesh m = w.toMesh();
    if (w.style == img::WarpStyle::Cylinder && w.values.size() == 7) { // les cinq poignées du cylindre
        const auto h = img::CylinderValues::fromValues(w.values).handlePoints();
        for (size_t i = 0; i < h.size(); ++i)
            if (near(h[i])) return WarpCylinder + static_cast<int>(i);
    } else if (w.style == img::WarpStyle::Custom && w.mesh) {
        const size_t nx = m.nx();
        for (int pass = 0; pass < 2; ++pass) // les ancres d'abord, puis les poignées
            for (size_t k = 0; k < m.points.size(); ++k) {
                const size_t i = k % nx, j = k / nx;
                const bool anchor = i % 3 == 0 && j % 3 == 0, handle = (i % 3 == 0) != (j % 3 == 0);
                if ((pass == 0 ? anchor : handle) && near(m.points[k])) return WarpPoint + static_cast<int>(k);
            }
    } else if (const auto h = w.bendHandle(); h && near(*h)) {
        return WarpBend;
    }
    const QPointF d = toDoc(pos);
    const auto [s, t] = m.paramAt({d.x(), d.y()});
    const img::P2 q = m.eval(s, t);
    return std::hypot(q[0] - d.x(), q[1] - d.y()) * zoom_ <= 3 ? int(TransformMove) : int(TransformRotate);
}

// Glisser : la poignée d'inflexion règle la courbure du style ; un point de la grille l'emmène avec ses voisins
// (règles de PhotoCraft) ; un glisser dans un carreau tire la surface. Un style ne se tire pas : seule sa
// poignée bouge, comme dans Photoshop.
void CanvasWidget::dragWarp(QPointF mouse)
{
    TransformState t = transformStart_;
    img::Warp& w = *t.warp;
    const img::P2 d{mouse.x() - pressDoc_.x(), mouse.y() - pressDoc_.y()};
    if (transformPart_ == WarpMarquee) {
        warpMarquee_ = QRectF(fromDoc(pressDoc_), fromDoc(mouse)).normalized();
        update();
        return;
    }
    if (transformPart_ == WarpBend) {
        w.bend = std::round(w.bendForHandle({mouse.x(), mouse.y()}) * 10) / 10;
    } else if (w.style == img::WarpStyle::Cylinder && w.values.size() == 7) {
        // Une poignée règle ses valeurs, la surface déplace tout le cylindre ; des valeurs sans cylindre sont refusées
        img::CylinderHandle handle = img::CylinderHandle::Surface;
        if (transformPart_ >= WarpCylinder && transformPart_ < WarpCylinder + 5) handle = static_cast<img::CylinderHandle>(transformPart_ - WarpCylinder);
        else if (transformPart_ != TransformMove) return;
        if (!w.setCylinder(img::CylinderValues::fromValues(w.values).moved(handle, d).values(), w.bounds)) return;
    } else if (w.style == img::WarpStyle::Custom && w.mesh) {
        const std::vector<img::P2> base = w.mesh->points;
        if (transformPart_ >= WarpPoint) {
            const size_t k = static_cast<size_t>(transformPart_ - WarpPoint);
            if (warpToggle_) { // Maj + glisser une ancre : elle se déplace, seule si elle n'était pas choisie
                if (QLineF(fromDoc(pressDoc_), fromDoc(mouse)).length() < 3) return;
                warpToggle_ = false;
                const std::vector<size_t> sel = warpSelection();
                if (std::find(sel.begin(), sel.end(), k) == sel.end()) setWarpSelection({k});
            }
            const std::vector<size_t> sel = warpSelection();
            if (std::find(sel.begin(), sel.end(), k) != sel.end()) w.mesh->dragPoints(base, sel, k, d);
            else w.dragPoint(base, k, d);
        } else if (transformPart_ == TransformMove) {
            w.mesh->pull(base, warpGrab_.first, warpGrab_.second, d);
        } else {
            return;
        }
    } else if (transformPart_ == TransformMove) {
        t.nudgeWarp(d[0], d[1]); // dans un style : toute la déformation se déplace, et le style reste (PhotoCraft #29968)
    } else {
        return;
    }
    tools_->transform = t;
    update();
    emit transformChanged();
}

std::vector<size_t> CanvasWidget::warpSelection() const
{
    const TransformState& t = tools_->transform;
    if (!t.warp || t.warp->style != img::WarpStyle::Custom || !t.warp->mesh) return {};
    const img::BezierMesh& m = *t.warp->mesh;
    if (warpSelectedKnots_.first != m.us || warpSelectedKnots_.second != m.vs) return {};
    std::vector<size_t> out;
    for (const size_t k : warpSelected_)
        if (k < m.points.size()) out.push_back(k);
    return out;
}

void CanvasWidget::setWarpSelection(std::vector<size_t> anchors)
{
    warpSelected_ = std::move(anchors);
    const TransformState& t = tools_->transform;
    if (t.warp && t.warp->mesh) warpSelectedKnots_ = {t.warp->mesh->us, t.warp->mesh->vs};
    update();
}

// Fin d'un glisser de la déformation : le rectangle ajoute les ancres qu'il entoure ; Maj + clic sans glisser
// ajoute l'ancre ou la retire
void CanvasWidget::releaseWarp()
{
    const TransformState& t = tools_->transform;
    if (!t.warp || !t.warp->mesh || t.warp->style != img::WarpStyle::Custom) {
        warpMarquee_.reset();
        warpToggle_ = false;
        return;
    }
    const img::BezierMesh& m = *t.warp->mesh;
    std::vector<size_t> sel = warpSelection();
    if (transformPart_ == WarpMarquee && warpMarquee_) {
        const size_t nx = m.nx();
        for (size_t k = 0; k < m.points.size(); ++k)
            if (k % nx % 3 == 0 && k / nx % 3 == 0 && warpMarquee_->contains(fromDoc(QPointF(m.points[k][0], m.points[k][1]))) &&
                std::find(sel.begin(), sel.end(), k) == sel.end())
                sel.push_back(k);
        if (!sel.empty()) warpClick_ = m.points[sel.front()];
        setWarpSelection(std::move(sel));
    } else if (warpToggle_ && transformPart_ >= WarpPoint) {
        const size_t k = static_cast<size_t>(transformPart_ - WarpPoint);
        if (const auto at = std::find(sel.begin(), sel.end(), k); at != sel.end()) sel.erase(at);
        else sel.push_back(k);
        setWarpSelection(std::move(sel));
    }
    warpMarquee_.reset();
    warpToggle_ = false;
    update();
}

// La boîte ouverte a ses propres pas, que reprennent Annuler et Rétablir : ils ne touchent ni le document ni son historique
// (PhotoCraft, commit.rs step). Le premier est l'ouverture : la boîte, ou la grille qu'ouvre Déformation (#29243). Une poignée
// produit un seul pas au relâchement ; des flèches rapprochées, un champ glissé ou en cours de saisie n'en font qu'un.
void CanvasWidget::openWarpSteps()
{
    warpSteps_.assign(1, {transformMode_, tools_->transform});
    warpStep_ = 0;
    stepRun_ = nullptr;
}

void CanvasWidget::rememberWarpStep()
{
    const bool nudged = std::exchange(stepNudge_, false);
    if (!isTransforming()) {
        warpSteps_.clear();
        warpStep_ = 0;
        stepRun_ = nullptr;
        return;
    }
    if (warpSteps_.empty() || drag_ == Drag::Transform) return;
    const auto& t = tools_->transform;
    // Le mode, l'interpolation et les réglages de la barre ne sont pas des pas
    const auto same = [&t](const TransformState& o) {
        if (o.warp != t.warp || o.held != t.held || o.stored != t.stored || o.box != t.box || o.ref != t.ref) return false;
        if (o.quad.has_value() == t.quad.has_value() || t.warp || t.held)
            return o.quad == t.quad && o.x == t.x && o.y == t.y && o.scaleX == t.scaleX && o.scaleY == t.scaleY && o.angle == t.angle &&
                   o.skewX == t.skewX && o.skewY == t.skewY;
        // Torsion et Perspective passent la boîte en coins libres, à la même place
        for (const QPointF& c : {t.box.topLeft(), t.box.topRight(), t.box.bottomRight(), t.box.bottomLeft()})
            if (const QPointF off = o.map(c) - t.map(c); std::hypot(off.x(), off.y()) > 1e-6) return false;
        return true;
    };
    ValueScrub* scrub = ValueScrub::current();
    QWidget* focus = QApplication::focusWidget();
    const bool typing = focus && focus != this && (qobject_cast<QAbstractSpinBox*>(focus) || qobject_cast<QLineEdit*>(focus));
    // Les rotations et symétries cliquées à la suite dans la barre des tâches n'en font qu'un (PhotoCraft #19622)
    const QObject* run = stepBar_ ? stepBar_ : nudged ? static_cast<QObject*>(this) : scrub ? static_cast<QObject*>(scrub) : typing ? focus : nullptr;
    const bool joins = run && run == stepRun_ && warpStep_ > 0 && warpStep_ + 1 == warpSteps_.size() && (!nudged || (nudgePause() > 0 && nudgeClock_.elapsed() < nudgePause()));
    if (!joins && same(warpSteps_[warpStep_].second)) return;
    if (nudged) nudgeClock_.start();
    stepRun_ = run;
    stepBarRun_ = stepBar_;
    if (scrub) connect(scrub, &ValueScrub::finished, this, [this] { stepRun_ = nullptr; }, Qt::SingleShotConnection);
    if (joins) {
        if (!same(warpSteps_[warpStep_ - 1].second)) {
            warpSteps_[warpStep_] = {transformMode_, t};
            return;
        }
        warpSteps_.pop_back(); // revenue où elle était : il n'y a plus de pas
        --warpStep_;
        stepRun_ = nullptr;
        return;
    }
    warpSteps_.resize(warpStep_ + 1);
    if (warpSteps_.size() == 64) warpSteps_.erase(warpSteps_.begin());
    warpSteps_.emplace_back(transformMode_, t);
    warpStep_ = warpSteps_.size() - 1;
}

bool CanvasWidget::canStepWarp(int by) const
{
    return isTransforming() && !warpSteps_.empty() && (by < 0 ? warpStep_ > 0 : warpStep_ + 1 < warpSteps_.size());
}

bool CanvasWidget::stepWarp(int by)
{
    if (!canStepWarp(by) || drag_ == Drag::Transform) return false; // rien au milieu d'un glisser
    warpStep_ = by < 0 ? warpStep_ - 1 : warpStep_ + 1;
    stepRun_ = nullptr;
    const auto& [mode, state] = warpSteps_[warpStep_];
    TransformState& t = tools_->transform;
    if (state.warp.has_value() != t.warp.has_value()) transformMode_ = mode;
    const TransformState now = std::exchange(t, state);
    t.method = now.method, t.methodPicked = now.methodPicked, t.link = now.link, t.casLink = now.casLink;
    t.casAmount = now.casAmount, t.casProtect = now.casProtect, t.casSkin = now.casSkin;
    if ((transformMode_ == TransformMode::Distort || transformMode_ == TransformMode::Perspective) && !t.warp && !t.held && !t.quad) t.makeQuad();
    warpSelected_.clear();
    warpClick_.reset();
    updateCursorShape();
    update();
    emit transformChanged();
    return true;
}

void CanvasWidget::toggleWarp()
{
    if (!isTransforming()) return;
    const TransformState& t = tools_->transform;
    const bool leaves = t.warp.has_value(), untouched = t.isIdentity();
    beginTransform(leaves ? TransformMode::Free : TransformMode::Warp);
    freeWarp_ = leaves ? bool(t.held) : untouched && t.warp;
}

void CanvasWidget::warpSplit(img::WarpSplit how)
{
    if (!isTransforming() || session_->linkedToBackground() || session_->transformsType()) return;
    TransformState& t = tools_->transform;
    if (!openStoredWarp() && !t.makeWarp()) return;
    transformMode_ = TransformMode::Warp;
    if (t.warp->style == img::WarpStyle::Cylinder) return; // un cylindre n'a pas de fractionnement (PhotoCraft)
    if (t.warp->style != img::WarpStyle::Custom) t.warp = img::resizeWarp(*t.warp, 1);
    if (how == img::WarpSplit::Remove) {
        // Une seule ancre choisie désigne ses lignes : les deux à un croisement (PhotoCraft #27818)
        const std::vector<size_t> sel = warpSelection();
        if (auto w = img::splitWarp(*t.warp, warpClick_, how, sel.size() == 1 ? std::optional(sel.front()) : std::nullopt)) t.warp = std::move(w);
        else emit message(tr("Aucun fractionnement à supprimer à cet endroit."));
    } else {
        t.pendingSplit = how;
    }
    updateCursorShape();
    update();
    emit transformChanged();
}

std::optional<size_t> CanvasWidget::pickedSplitPoint() const
{
    if (!isTransforming()) return std::nullopt;
    const std::vector<size_t> sel = warpSelection();
    if (sel.size() != 1 || !tools_->transform.warp->mesh->isSplitPoint(sel.front())) return std::nullopt;
    return sel.front();
}

bool CanvasWidget::pickedWarpCrossing() const
{
    if (!isTransforming()) return false;
    const std::vector<size_t> sel = warpSelection();
    if (sel.size() != 1) return false;
    const img::BezierMesh& mesh = *tools_->transform.warp->mesh;
    const size_t nx = mesh.nx(), ny = mesh.points.size() / nx, x = sel.front() % nx, y = sel.front() / nx;
    return x % 3 == 0 && y % 3 == 0 && x > 0 && y > 0 && x + 1 < nx && y + 1 < ny;
}

bool CanvasWidget::convertWarpAnchor()
{
    const auto picked = pickedSplitPoint();
    if (!picked) return false;
    if (!tools_->transform.warp->convertAnchor(*picked)) return false;
    update();
    emit transformChanged();
    return true;
}

bool CanvasWidget::openTypeWarp()
{
    if (!session_->transformsType()) return false;
    tools_->transform.nudged = {0, 0};
    tools_->transform.warpType(*session_->floatingLayer().text);
    return true;
}

bool CanvasWidget::openStoredWarp()
{
    TransformState& t = tools_->transform;
    if (t.warp || t.held || !t.isIdentity()) return false; // une boîte déjà déplacée part de ce qu'elle montre (PhotoCraft)
    const img::StoredWarp* w = session_->storedWarp();
    if (!w) return false;
    t.warp = w->warp;
    t.flat = w->plain;
    t.stored = TransformState::StoredWarp{w->warp, w->box, w->overSource, false};
    return true;
}

// Les pixels que montre l'aperçu : ceux d'avant la déformation enregistrée tant qu'elle est ouverte
void CanvasWidget::showStoredWarp()
{
    const TransformState& t = tools_->transform;
    if (isTransforming()) session_->showTypeWarp(t.typeWarp ? std::optional(t.typeWarpAtRest()) : std::nullopt);
    if (isTransforming()) session_->showStoredWarp(t.stored && (t.warp || t.held) ? std::optional(t.stored->overSource) : std::nullopt);
}

void CanvasWidget::resetWarp()
{
    TransformState& t = tools_->transform;
    if (!isTransforming() || !t.warp) return;
    t.resetWarp();
    rememberWarpStep();
    warpSelected_.clear();
    warpClick_.reset();
    warpChanged();
}

void CanvasWidget::setWarpGrid(int columns, int rows)
{
    TransformState& t = tools_->transform;
    if (!isTransforming() || !t.warp || t.typeWarp) return;
    t.setWarpGrid(size_t(columns), size_t(rows > 0 ? rows : columns));
    rememberWarpStep();
    warpSelected_.clear();
    warpClick_.reset();
    warpChanged();
}

void CanvasWidget::warpChanged()
{
    updateCursorShape();
    update();
    emit transformChanged();
}

// Aperçu de la déformation : les pixels flottants passés par la grille, calculés à la taille de l'affichage (au
// plus). La vue et la vignette du panneau Navigation partagent ce calcul.
void CanvasWidget::paintWarpImage(QPainter& p, const QTransform& view, const img::Warp& w)
{
    const img::Layer& layer = session_->floatingLayer();
    const QImage& src = session_->floatingImage();
    const QRect sr = session_->floatingRect();
    // Échelle de calcul : celle de l'affichage, sans dépasser 1 ni environ 2 millions de pixels
    double k = std::min(1.0, zoom_);
    if (const double area = double(sr.width()) * sr.height() * k * k; area > 2e6) k *= std::sqrt(2e6 / area);
    k = std::max(k, 1e-3);
    if (!maskedPreview_.shown && (!warpPreviewOf_ || !(*warpPreviewOf_ == w) || warpPreviewScale_ != k)) {
        warpPreviewOf_ = w;
        warpPreviewScale_ = k;
        warpPreview_ = QImage();
        if (!src.isNull()) {
            const int sw = std::max(1, int(std::lround(sr.width() * k))), sh = std::max(1, int(std::lround(sr.height() * k)));
            const double kx = double(sw) / sr.width(), ky = double(sh) / sr.height();
            const QImage scaled = (k == 1.0 ? src : src.scaled(sw, sh, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)).convertToFormat(QImage::Format_RGBA8888_Premultiplied);
            const int ox = int(std::lround(sr.x() * kx)), oy = int(std::lround(sr.y() * ky));
            img::Layer l;
            l.pixels.writeRect({ox, oy, sw, sh}, scaled.constBits(), scaled.bytesPerLine());
            // Contour net comme à la validation (warpedLayerMesh)
            const img::PixelFormat& format = session_->doc().color.format;
            const bool hard = tools_->imageInterpolation == img::Resample::Nearest && !layer.smart && !layer.shape && format.mode == img::ColorMode::Rgb &&
                              format.sample != img::SampleType::F32;
            const std::array<double, 4> box{w.bounds[0] * kx, w.bounds[1] * ky, w.bounds[2] * kx, w.bounds[3] * ky};
            const img::Layer out = img::forwardWarpedLayer(
                l, box,
                [&w, kx, ky](double x, double y) {
                    const auto [a, b] = w.map(x / kx, y / ky);
                    return std::pair{a * kx, b * ky};
                },
                img::Resample::Bilinear, 4, hard);
            const img::Rect b = out.bounds();
            if (!b.empty()) {
                warpPreview_ = QImage(b.w, b.h, QImage::Format_RGBA8888_Premultiplied);
                out.pixels.readRect(b.translated(-out.x, -out.y), warpPreview_.bits(), warpPreview_.bytesPerLine());
                warpPreviewRect_ = QRectF(b.x / kx, b.y / ky, b.w / kx, b.h / ky);
            }
        }
    }
    if (!session_->transformingOutline() && layer.visible && !maskedPreview_.shown && !warpPreview_.isNull()) {
        p.save();
        p.setTransform(view, true);
        p.setOpacity(layer.opacity / 255.0);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.drawImage(warpPreviewRect_, displayed(warpPreview_));
        p.restore();
    }
}

void CanvasWidget::paintWarpGrid(QPainter& p, const img::Warp& w)
{
    p.save();
    // Grille : les bornes des carreaux, et les lignes de repère entre elles
    const img::BezierMesh m = w.toMesh();
    const auto curve = [&](bool alongT, double at) {
        QPolygonF line;
        for (int i = 0; i <= 48; ++i) {
            const double v = i / 48.0;
            const img::P2 q = alongT ? m.eval(at, v) : m.eval(v, at);
            line << fromDoc(QPointF(q[0], q[1]));
        }
        return line;
    };
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setBrush(Qt::NoBrush);
    const auto stroke = [&](const QPolygonF& line) {
        p.setPen(QPen(QColor(0, 0, 0, 160), 1));
        p.drawPolyline(line);
        p.setPen(QPen(Qt::white, 1));
        p.drawPolyline(line);
    };
    if (w.style == img::WarpStyle::Cylinder && w.values.size() == 7) {
        // Cylindre (PhotoCraft #12513) : son contour, le milieu et les tiers de la hauteur ; cinq poignées carrées
        for (const double u : {0.0, 0.5, 1.0}) stroke(curve(true, u));
        for (const double v : {0.0, 1.0 / 3.0, 2.0 / 3.0, 1.0}) stroke(curve(false, v));
        p.setRenderHint(QPainter::Antialiasing, false);
        p.setBrush(Qt::white);
        p.setPen(QPen(QColor(0, 0, 0, 160), 1));
        for (const img::P2& h : img::CylinderValues::fromValues(w.values).handlePoints()) {
            const QPointF a = fromDoc(QPointF(h[0], h[1]));
            p.drawRect(QRectF(std::round(a.x()) - 3.5, std::round(a.y()) - 3.5, 7, 7));
        }
        p.restore();
        return;
    }
    // Les repères d'abord, sous les lignes de la grille : autant dans chaque carreau
    const WarpGuides& guides = tools_->warpGuides;
    if (guides.show == WarpGuides::Show::Always || (guides.show == WarpGuides::Show::Auto && drag_ == Drag::Transform)) {
        const QColor picked = WarpGuides::colors()[static_cast<size_t>(guides.color)].second;
        QColor line = picked.isValid() ? picked : QColor(Qt::white), shade(0, 0, 0, picked.isValid() ? 0 : 160 * guides.opacity / 100);
        line.setAlphaF(static_cast<float>(guides.opacity) / 100.f);
        const auto between = [&](const std::vector<double>& knots, bool alongT) {
            for (size_t i = 0; i + 1 < knots.size(); ++i)
                for (int k = 1; k <= guides.density; ++k) {
                    const QPolygonF at = curve(alongT, knots[i] + (knots[i + 1] - knots[i]) * k / (guides.density + 1));
                    for (const QColor& color : {shade, line})
                        if (color.alpha()) p.setPen(QPen(color, 1)), p.drawPolyline(at);
                }
        };
        between(m.us, true);
        between(m.vs, false);
    }
    for (double u : m.us) stroke(curve(true, u));
    for (double v : m.vs) stroke(curve(false, v));
    if (w.style == img::WarpStyle::Custom && w.mesh) {
        const size_t nx = m.nx(), ny = m.ny();
        const auto at = [&](size_t i, size_t j) { return fromDoc(QPointF(m.points[j * nx + i][0], m.points[j * nx + i][1])); };
        for (size_t j = 0; j < ny; j += 3)
            for (size_t i = 0; i < nx; i += 3) {
                const QPointF a = at(i, j);
                const std::array<std::pair<std::ptrdiff_t, std::ptrdiff_t>, 4> around{{{-1, 0}, {1, 0}, {0, -1}, {0, 1}}};
                for (const auto& [di, dj] : around) {
                    const std::ptrdiff_t hi = std::ptrdiff_t(i) + di, hj = std::ptrdiff_t(j) + dj;
                    if (hi < 0 || hj < 0 || hi >= std::ptrdiff_t(nx) || hj >= std::ptrdiff_t(ny)) continue;
                    const QPointF h = at(size_t(hi), size_t(hj));
                    p.setPen(QPen(QColor(255, 255, 255, 200), 1));
                    p.drawLine(a, h);
                    p.setBrush(Qt::white);
                    p.setPen(QPen(QColor(0, 0, 0, 160), 1));
                    p.drawEllipse(h, 2.5, 2.5);
                    p.setBrush(Qt::NoBrush);
                }
            }
        p.setRenderHint(QPainter::Antialiasing, false);
        p.setPen(QPen(QColor(0, 0, 0, 160), 1));
        const std::vector<size_t> sel = warpSelection();
        for (size_t j = 0; j < ny; j += 3)
            for (size_t i = 0; i < nx; i += 3) {
                const QPointF a = at(i, j);
                // Une ancre choisie, ou dans le rectangle en cours, est pleine
                const bool chosen = std::find(sel.begin(), sel.end(), j * nx + i) != sel.end() || (warpMarquee_ && warpMarquee_->contains(a));
                p.setBrush(chosen ? QColor(Qt::black) : QColor(Qt::white));
                p.setPen(QPen(chosen ? QColor(255, 255, 255, 220) : QColor(0, 0, 0, 160), 1));
                p.drawRect(QRectF(std::round(a.x()) - 3.5, std::round(a.y()) - 3.5, 7, 7));
            }
        if (warpMarquee_) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(0, 0, 0, 160), 1));
            p.drawRect(*warpMarquee_);
            p.setPen(QPen(Qt::white, 1, Qt::DashLine));
            p.drawRect(*warpMarquee_);
        }
    } else if (const auto h = w.bendHandle()) {
        p.setRenderHint(QPainter::Antialiasing, false);
        p.setBrush(Qt::white);
        p.setPen(QPen(QColor(0, 0, 0, 160), 1));
        const QPointF a = fromDoc(QPointF((*h)[0], (*h)[1]));
        p.drawRect(QRectF(std::round(a.x()) - 3.5, std::round(a.y()) - 3.5, 7, 7));
    }
    p.restore();
}

// Curseur d'une poignée : flèche dans la direction de la poignée vue depuis le centre de la boîte.
QCursor CanvasWidget::transformCursor(int part, Qt::KeyboardModifiers mods) const
{
    if (tools_->transform.warp) { // Déformation : flèche, croix pour placer un fractionnement
        if (tools_->transform.pendingSplit) return QCursor(Qt::CrossCursor);
        return QCursor(part >= WarpBend || (part >= WarpCylinder && part < WarpCylinder + 5) ? Qt::PointingHandCursor : Qt::ArrowCursor);
    }
    if (part == TransformMove) return QCursor(Qt::SizeAllCursor);
    if (part == TransformPivot) { // flèche et cible, comme PhotoCraft
        static const QCursor cursor = [] {
            QPixmap pm(26, 26);
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing);
            // Noir, bordé de blanc, sous tous les thèmes (PhotoCraft #12587)
            p.translate(0.5, 0.5);
            p.setPen(QPen(Qt::white, 1));
            p.setBrush(Qt::black);
            p.drawPolygon(QPolygonF({{1, 1}, {1, 17}, {5, 13.5}, {7.5, 19.5}, {10, 18.5}, {7.5, 12.5}, {12, 12.5}}));
            p.setBrush(Qt::NoBrush);
            const QPointF target(17, 18);
            for (const auto& [color, width] : {std::pair{Qt::white, 3}, std::pair{Qt::black, 1}}) {
                p.setPen(QPen(color, width));
                p.drawEllipse(target, 3.2, 3.2);
                for (const QPointF d : {QPointF(1, 0), QPointF(0, 1), QPointF(-1, 0), QPointF(0, -1)}) p.drawLine(target + d * 3.5, target + d * 5);
            }
            p.end();
            return QCursor(pm, 1, 1);
        }();
        return cursor;
    }
    // Plus loin, un clic valide la boîte : la flèche, sauf avec Ctrl ou Maj (PhotoCraft #19616)
    if (part == TransformRotate && transformMode_ == TransformMode::Free && !tools_->transform.warp &&
        !(mods & (Qt::ControlModifier | Qt::ShiftModifier)) && !nearTransform(lastPos_))
        return QCursor(Qt::ArrowCursor);
    if (part == TransformRotate && !tools_->transform.warp && (transformMode_ == TransformMode::Skew || transformMode_ == TransformMode::Distort)) return QCursor(Qt::ArrowCursor);
    if (part == TransformRotate || transformMode_ == TransformMode::Rotate)
        return QCursor(icons::pixmap(QStringLiteral("rotate-cw"), 20, Qt::white), 10, 10);
    const TransformState& t = tools_->transform;
    return QCursor(resizeShape(t.map(boxHandle(t.box, part)) - t.map(t.box.center())));
}

QPointF CanvasWidget::handleDirection(int part)
{
    static constexpr QPointF directions[] = {{-1, -1}, {0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}};
    return directions[part % 8];
}

// Une poignée montre la flèche du sens dans lequel elle tire à l'écran : l'affichage tourné ou en miroir la tourne aussi (PhotoCraft #5188)
Qt::CursorShape CanvasWidget::resizeShape(QPointF direction) const
{
    static constexpr Qt::CursorShape shapes[] = {Qt::SizeHorCursor, Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor};
    const QPointF shown = viewRotation().map(direction) - viewRotation().map(QPointF());
    return shapes[(4 + static_cast<int>(std::lround(std::atan2(shown.y(), shown.x()) * 4 / kPi))) % 4];
}

// L’animation reste en pixels de la vue. La sélection conserve son masque d’origine pendant
// le geste, comme la projection de PhotoCraft (transform_tool/draw.rs, selection_map).
void CanvasWidget::paintTransformSelection(QPainter& p, const img::Warp* warp)
{
    transformedAnts_ = {};
    if ((!camBox_ && !session_->transformingSelection()) || !extras_.selectionEdges || ants_.empty()) return;
    const auto& t = camBox_ ? camBox_->t : tools_->transform;
    const QPointF offset = camBox_ ? QPointF(camBox_->offset) : QPointF();
    const auto matrix = t.matrix();
    const auto quad = t.placed ? t.docProjection() : t.homography();
    if (!warp && (t.quad || t.placed ? !quad.has_value() : !matrix.invertible())) return;
    const auto depth = [&](QPointF v) { return quad->m[6] * v.x() + quad->m[7] * v.y() + quad->m[8]; };
    const double front = quad ? depth((t.placed ? t.placed->frame : t.box).center()) : 1;
    const auto map = [&](QPointF v) -> std::optional<QPointF> {
        const double x = v.x(), y = v.y();
        QPointF q;
        if (warp) {
            const auto [u, w] = warp->map(x, y);
            q = {u, w};
        } else if (quad) {
            if (depth(v) * front <= 0) return {};
            const auto [u, w] = quad->apply(x, y);
            q = {u, w};
        } else q = {matrix.a * x + matrix.c * y + matrix.tx, matrix.b * x + matrix.d * y + matrix.ty};
        if (!std::isfinite(q.x()) || !std::isfinite(q.y())) return {};
        return fromDoc(q);
    };

    // QPainter applique setBrushOrigin aux remplissages, pas à la texture du stylo.
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    const auto& doc = session_->doc();
    const QRectF page(offset_, QSizeF(doc.width() * zoom_, doc.height() * zoom_));
    p.setClipRect(page, Qt::IntersectClip);
    const AntsScale ants(p);
    QBrush brush = ants.brush();
    brush.setTransform(brush.transform() * QTransform::fromTranslate(antsPhase_ * ants.line, 0));
    p.setPen(QPen(brush, ants.line));
    QRectF painted;
    for (const auto& e : ants_) {
        const QPointF a = QPointF(e.x0, e.y0) + offset, b = QPointF(e.x1, e.y1) + offset;
        // Une arête droite peut suivre plusieurs carreaux courbes de la grille de déformation.
        const int steps = warp ? int(std::clamp(std::ceil(QLineF(a, b).length() * zoom_ / 6), 1., 512.)) : 1;
        auto prev = map(a);
        for (int i = 1; i <= steps; ++i) {
            auto next = map(i == steps ? b : a + (b - a) * (double(i) / steps));
            if (prev && next) {
                const QRectF area = QRectF(*prev, *next).normalized().adjusted(-2, -2, 2, 2).intersected(page);
                if (!area.isEmpty()) {
                    painted = painted.united(area);
                    p.drawLine(ants.to.map(*prev), ants.to.map(*next));
                }
            }
            prev = next;
        }
    }
    transformedAnts_ = painted.toAlignedRect();
    p.restore();
}

// Le fond et les calques qui recouvrent la transformation restent fixes pendant le
// geste. Navigation les réduit une seule fois, à la taille de sa vignette (#17186).
QImage CanvasWidget::navigatorThumbnail(int maxSide, QImage& below, QImage& above)
{
    const TransformState& t = tools_->transform;
    // Avec « Afficher le calque actif seul », la vignette ne montre que lui, comme la vue
    const uint64_t only = session_->activeLayerOnly() && session_->doc().activeLayer() ? session_->doc().activeLayer()->uid : 0;
    const auto miniature = [&](const img::Document& doc) {
        if (!only) return displayed(imageio::thumbnail(doc, maxSide));
        img::Document copy = doc;
        copy.hideBeside(only, session_->doc());
        return displayed(imageio::thumbnail(copy, maxSide));
    };
    if (!isTransforming() || session_->transformingOutline() || session_->transformingPath() || frameTransform_ || t.puppet || t.perspective)
        return only ? miniature(session_->doc()) : session_->thumbnail(maxSide);

    refreshDisplay();
    // Le canevas a déjà recomposé la pile avec le masque resté en place.
    if (previewsInPlace()) return miniature(displayDocument());

    const img::Document& doc = session_->doc();
    if (below.isNull()) {
        const int top = session_->floatingTop();
        if (top + 1 == doc.layerCount()) {
            below = miniature(doc);
        } else {
            img::Document part = doc;
            part.hideLayersAbove(top);
            below = miniature(part);
            part = doc;
            for (int i = 0; i <= top; ++i) part.layer(i).visible = false;
            above = miniature(part);
        }
    }
    QImage out = below;
    if (out.isNull()) return {};
    QPainter p(&out);
    const QTransform view = QTransform::fromScale(double(out.width()) / doc.width(), double(out.height()) / doc.height());
    paintTransformImage(p, view, out.size());
    if (!above.isNull()) p.drawImage(0, 0, above);
    p.end();
    return out;
}

// Uniquement les pixels mobiles. Les poignées, la grille et le contour de
// sélection restent réservés au canevas.
void CanvasWidget::paintTransformImage(QPainter& p, const QTransform& view, QSize target)
{
    showStoredWarp();
    const TransformState& t = tools_->transform;
    if (t.warp && !t.typeWarp) {
        paintWarpImage(p, view, *t.warp);
        return;
    }
    const img::Affine m = t.typeWarp ? img::Affine::translation(t.typeShift().x(), t.typeShift().y()) : t.matrix();
    QTransform world(m.a, m.b, m.c, m.d, m.tx, m.ty);
    if (t.quad) {
        QPolygonF to;
        for (const QPointF& c : *t.quad) to << c;
        QTransform::quadToQuad(QPolygonF(t.box).mid(0, 4), to, world);
    }
    if (t.placed) {
        const auto h = t.docProjection();
        if (!h) return;
        const auto& n = h->m;
        world = QTransform(n[0], n[3], n[6], n[1], n[4], n[7], n[2], n[5], n[8]);
    }
    if (const auto landed = session_->landing({{world.m11(), world.m21(), world.m31(), world.m12(), world.m22(), world.m32(), world.m13(), world.m23(), world.m33()}}))
        world = QTransform::fromTranslate(landed->tx, landed->ty);
    const img::Layer& layer = session_->floatingLayer();
    const bool overlay = !session_->transformingOutline() && layer.visible && !maskedPreview_.shown;
    if (t.held) {
        if (const auto w = t.carriedWarp()) paintWarpImage(p, view, *w);
    } else if (overlay && t.contentAware) {
        // Echelle basée sur le contenu : l'aperçu calculé sur une copie réduite, à la place de l'image étirée
        const QRectF dst = QRectF(t.map(t.box.topLeft()), t.map(t.box.bottomRight())).normalized();
        const QSize size = contentAwareTarget().size(); // celle de la validation
        p.save();
        p.setTransform(view, true);
        p.setOpacity(layer.opacity / 255.0);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.drawImage(dst, displayed(contentAwareImage(size)));
        p.restore();
    } else if (overlay && (!session_->floatingClipBase().isNull() || !session_->floatingClipped().empty())) {
        // Groupe d'écrêtage : le calque ne se montre qu'à travers sa base, qui reste ; une base emporte les calques
        // écrêtés sur elle, qui restent en place et se montrent à travers elle (PhotoCraft)
        const double dpr = p.device()->devicePixelRatioF();
        QImage group((QSizeF(target) * dpr).toSize(), QImage::Format_RGBA8888_Premultiplied);
        group.setDevicePixelRatio(dpr);
        group.fill(Qt::transparent);
        const auto draw = [&](QImage& to, const QTransform& m, QPointF at, const QImage& image, QPainter::CompositionMode mode) {
            QPainter q(&to);
            q.setCompositionMode(mode);
            q.setRenderHint(QPainter::SmoothPixmapTransform, previewMethod() != img::Resample::Nearest);
            q.setTransform(m);
            q.drawImage(at, image);
        };
        {
            QPainter q(&group);
            q.setRenderHint(QPainter::SmoothPixmapTransform, previewMethod() != img::Resample::Nearest);
            q.setTransform(world * view);
            q.drawImage(QRectF(session_->floatingRect()), movingImage(world));
        }
        for (const QImage& image : session_->floatingClipped()) draw(group, view, {}, image, QPainter::CompositionMode_SourceAtop);
        if (const QImage& base = session_->floatingClipBase(); !base.isNull()) {
            QImage shape(group.size(), QImage::Format_RGBA8888_Premultiplied);
            shape.setDevicePixelRatio(dpr);
            shape.fill(Qt::transparent);
            draw(shape, view, {}, base, QPainter::CompositionMode_SourceOver);
            draw(group, {}, {}, shape, QPainter::CompositionMode_DestinationIn);
        }
        p.setOpacity(layer.opacity / 255.0);
        p.drawImage(0, 0, displayed(group));
        p.setOpacity(1);
    } else if (overlay) {
        p.save();
        p.setTransform(world * view, true);
        p.setOpacity(layer.opacity / 255.0);
        p.setRenderHint(QPainter::SmoothPixmapTransform, previewMethod() != img::Resample::Nearest);
        p.drawImage(QRectF(session_->floatingRect()), displayed(movingImage(world)));
        p.restore();
    }
}

// Point de référence : petit cercle barré d'une croix
static void drawReferencePoint(QPainter& p, QPointF c)
{
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(Qt::black, 3));
    p.drawEllipse(c, 4, 4);
    p.setPen(QPen(Qt::white, 1));
    p.drawEllipse(c, 4, 4);
    p.drawLine(c - QPointF(6, 0), c + QPointF(6, 0));
    p.drawLine(c - QPointF(0, 6), c + QPointF(0, 6));
}

void CanvasWidget::paintTransform(QPainter& p)
{
    const TransformState& t = tools_->transform;
    const QTransform view = QTransform::fromScale(zoom_, zoom_) * QTransform::fromTranslate(offset_.x(), offset_.y());
    if (t.puppet) {
        paintPuppet(p, view);
        return;
    }
    if (t.perspective) {
        paintPerspective(p, view);
        return;
    }
    p.save();
    // Au-delà du document, seules la boîte et ses poignées se montrent (PhotoCraft #2027)
    p.save();
    p.setClipRect(view.mapRect(QRectF(session_->docRect())), Qt::IntersectClip);
    paintTransformImage(p, view, size());
    p.restore();
    // Grille et repères par-dessus l'aperçu, sous la boîte (PhotoCraft #5086, #7781)
    paintGrid(p, rect());
    paintTileBounds(p);
    paintGuides(p);
    if (t.typeWarp) { // ni grille ni poignée sur un texte (PhotoCraft #12499), sauf d'un Cylindre (#28577)
        if (!t.typeStyle()) paintWarpGrid(p, *t.warp);
        p.restore();
        return;
    }
    if (t.warp) {
        paintTransformSelection(p, &*t.warp);
        paintWarpGrid(p, *t.warp);
        p.restore();
        return;
    }
    if (t.held) {
        if (const auto w = t.carriedWarp()) paintTransformSelection(p, &*w);
    } else if (!t.contentAware) paintTransformSelection(p);
    QPolygonF quad;
    for (int i = 0; i < 8; i += 2) quad << fromDoc(t.map(boxHandle(t.box, i)));
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(0, 0, 0, 160), 1));
    p.drawPolygon(quad);
    p.setPen(QPen(Qt::white, 1, Qt::DashLine));
    p.drawPolygon(quad);
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setBrush(Qt::white);
    p.setPen(QPen(QColor(0, 0, 0, 160), 1));
    for (int i = 0; i < 8; ++i) {
        const QPointF h = fromDoc(t.map(boxHandle(t.box, i)));
        p.drawRect(QRectF(std::round(h.x()) - 3.5, std::round(h.y()) - 3.5, 7, 7));
    }
    // Caché, le point de référence se voit pendant qu'Alt le déplace (PhotoCraft)
    if (tools_->showReferencePoint || (drag_ == Drag::Transform && transformPart_ == TransformPivot)) drawReferencePoint(p, fromDoc(t.pivot()));
    p.restore();
}

// Pendant un lasso polygonal ou un recadrage, Entrée et Échap (et les touches d'effacement pour le lasso)
// vont au tracé et non aux menus.
QPoint CanvasWidget::arrowDelta(const QKeyEvent* e)
{
    const int step = (e->modifiers() & Qt::ShiftModifier) ? 10 : 1;
    switch (e->key()) {
    case Qt::Key_Left: return {-step, 0};
    case Qt::Key_Right: return {step, 0};
    case Qt::Key_Up: return {0, -step};
    case Qt::Key_Down: return {0, step};
    default: return {};
    }
}

bool CanvasWidget::componentArrow(const QKeyEvent* e)
{
    return !(e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) && !arrowDelta(e).isNull();
}

bool CanvasWidget::event(QEvent* e)
{
    // Une boîte ouverte par le geste a pu fermer le document
    const auto follow = qScopeGuard([self = QPointer(this), e] {
        if (self) self->followReadout(e);
        if (self && std::exchange(self->gestureTold_, self->gesturing()) != self->gesturing()) emit self->gestureChanged();
    });
    followBrushPreview(e);
    if (e->type() == QEvent::DevicePixelRatioChange || e->type() == QEvent::Show) followDensity();
    // Qt fournit soit les incréments natifs du pavé tactile, soit un geste de pincement.
    // Ne jamais modifier les coordonnées de la vue au milieu d’un trait.
    const auto& prefs = extras_.prefs;
    if ((e->type() == QEvent::NativeGesture || e->type() == QEvent::Gesture) &&
        prefs.touchGestures && !pointerBusy() && !cropPending() && !isTransforming()) {
        const auto pinch = [this, &prefs](QPointF center, double factor, double degrees) {
            if (prefs.trackpadPinch && std::isfinite(factor) && factor > 0 && factor != 1)
                zoomTo(zoom_ * factor, wheelAnchor(unrotate(center)));
            if (prefs.trackpadRotate && std::isfinite(degrees) && degrees != 0)
                setViewAngle(viewAngle_ + (viewFlipped_ ? -degrees : degrees));
        };
        if (e->type() == QEvent::NativeGesture) {
            const auto* gesture = static_cast<QNativeGestureEvent*>(e);
            const auto type = gesture->gestureType();
            if ((type == Qt::BeginNativeGesture || type == Qt::EndNativeGesture) && (prefs.trackpadPinch || prefs.trackpadRotate)) {
                e->accept();
                return true;
            }
            if ((type == Qt::ZoomNativeGesture && prefs.trackpadPinch) || (type == Qt::RotateNativeGesture && prefs.trackpadRotate)) {
                pinch(gesture->position(), type == Qt::ZoomNativeGesture ? 1 + gesture->value() : 1,
                      type == Qt::RotateNativeGesture ? gesture->value() : 0);
                e->accept();
                return true;
            }
        } else if (prefs.trackpadPinch || prefs.trackpadRotate) {
            auto* gestures = static_cast<QGestureEvent*>(e);
            if (auto* g = static_cast<QPinchGesture*>(gestures->gesture(Qt::PinchGesture))) {
                if (g->state() != Qt::GestureCanceled)
                    pinch(g->centerPoint(), g->changeFlags().testFlag(QPinchGesture::ScaleFactorChanged) ? g->scaleFactor() : 1,
                          g->changeFlags().testFlag(QPinchGesture::RotationAngleChanged) ? g->rotationAngle() - g->lastRotationAngle() : 0);
                gestures->accept(g);
                return true;
            }
        }
    }
    if (e->type() == QEvent::FocusOut) {
        session_->endNudges();
        // La barre d'espace tenue suit le clavier : l'autre document s'il le reçoit, sinon elle ne vaut plus
        if (spaceDown_) holdSpace(qobject_cast<CanvasWidget*>(QApplication::focusWidget()));
        if (hintMods_) {
            hintMods_ = {};
            // La perte du focus peut survenir pendant la destruction de la fenêtre.
            QTimer::singleShot(0, this, &CanvasWidget::infoHintChanged);
        }
    }
    if (e->type() == QEvent::Show || e->type() == QEvent::Hide) syncObjectFinder();
    if (e->type() == QEvent::ShortcutOverride && (drag_ == Drag::Paint || (drag_ == Drag::Lasso && tools_->tool == Tool::Lasso)) && heldByStroke(*static_cast<QKeyEvent*>(e))) {
        e->accept(); // la touche vient ici, où elle ne fait rien
        return true;
    }
    if (e->type() == QEvent::ShortcutOverride && eraseKey(*static_cast<QKeyEvent*>(e))) { // elle n'affiche ni ne masque les couches
        e->accept();
        return true;
    }
    if (e->type() == QEvent::FocusOut) holdErase(false);
    if (e->type() == QEvent::ShortcutOverride && takesBlendKey(*static_cast<QKeyEvent*>(e))) { // Maj + Alt + F n'ouvre pas le menu Fichier
        e->accept();
        return true;
    }
    if (e->type() == QEvent::ShortcutOverride && textOverride(static_cast<QKeyEvent*>(e))) {
        e->accept();
        return true;
    }
    if (e->type() == QEvent::ShortcutOverride && camBox_) { // Entrée valide la boîte de Transformer en cas de dépôt, Échap l'abandonne
        const int key = static_cast<QKeyEvent*>(e)->key();
        if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Escape) {
            e->accept();
            return true;
        }
    }
    if (e->type() == QEvent::ShortcutOverride && isTransforming()) {
        const int key = static_cast<QKeyEvent*>(e)->key();
        if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Escape || key == Qt::Key_Left || key == Qt::Key_Right ||
            key == Qt::Key_Up || key == Qt::Key_Down ||
            ((isPuppetWarping() || isPerspectiveWarping()) && (key == Qt::Key_PageUp || key == Qt::Key_PageDown || key == Qt::Key_Delete || key == Qt::Key_Backspace)) ||
            (isPuppetWarping() && (static_cast<QKeyEvent*>(e)->matches(QKeySequence::SelectAll) ||
                                   (static_cast<QKeyEvent*>(e)->modifiers() == Qt::NoModifier &&
                                    (key == Qt::Key_Home || key == Qt::Key_End || key == Qt::Key_Insert || key == Qt::Key_H))))) {
            e->accept();
            return true;
        }
    }
    if (e->type() == QEvent::ShortcutOverride && (tools_->tool == Tool::Crop || (tools_->tool == Tool::PerspectiveCrop && (pquad_ || !pclicks_.empty())))) {
        const int key = static_cast<QKeyEvent*>(e)->key();
        if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Escape || cropKey(static_cast<QKeyEvent*>(e))) {
            e->accept();
            return true;
        }
    }
    if (e->type() == QEvent::ShortcutOverride && ToolState::pathTool(tools_->tool)) {
        const int key = static_cast<QKeyEvent*>(e)->key();
        if (textPathNudge(static_cast<QKeyEvent*>(e), false) || textPathStep(static_cast<QKeyEvent*>(e), false) ||
            ((tools_->tool == Tool::PathSelection || tools_->tool == Tool::DirectSelection) && !pathSel_.empty() &&
             componentArrow(static_cast<QKeyEvent*>(e))) ||
            ((key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Escape) && (penSub_ >= 0 || drag_ == Drag::Freeform || session_->pathAt(session_->toolPath()))) ||
            ((key == Qt::Key_Return || key == Qt::Key_Enter) && (static_cast<QKeyEvent*>(e)->modifiers() & Qt::ControlModifier) && session_->pathAt(session_->targetPath())) ||
            ((key == Qt::Key_Delete || key == Qt::Key_Backspace) && (!pathSel_.empty() || deletableTargetPath()))) {
            e->accept();
            return true;
        }
    }
    // Avant Qt, pour qui Tab change de champ
    if (e->type() == QEvent::KeyPress && textPathStep(static_cast<QKeyEvent*>(e), true)) return true;
    if (e->type() == QEvent::ShortcutOverride && tools_->tool == Tool::Gradient) {
        // Dégradé dynamique : Échap pendant un tracé, ← → Suppr et Retour arrière sur la ligne du calque Dégradé
        const auto* k = static_cast<QKeyEvent*>(e);
        const bool plain = !(k->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));
        const LiveGradientStop sel = liveGradientSelection();
        const bool removes = sel.index >= 0 && !sel.midpoint &&
                             (liveFocus_.part == LivePart::Stop || liveFocus_.part == LivePart::Start || liveFocus_.part == LivePart::End);
        const bool line = liveGradientLayer() >= 0 && drag_ == Drag::None && plain &&
                          (k->key() == Qt::Key_Left || k->key() == Qt::Key_Right || ((k->key() == Qt::Key_Delete || k->key() == Qt::Key_Backspace) && removes));
        if ((k->key() == Qt::Key_Escape && (drag_ == Drag::Gradient || drag_ == Drag::LiveGradient)) || line || gradientPickerKey(k)) {
            e->accept();
            return true;
        }
    }
    if (e->type() == QEvent::ShortcutOverride && (drag_ == Drag::ShapeBox || drag_ == Drag::TextPath || drag_ == Drag::Quick || drag_ == Drag::Count || drag_ == Drag::Sampler || drag_ == Drag::Ruler || drag_ == Drag::Bucket || drag_ == Drag::Slice || drag_ == Drag::Guide || drag_ == Drag::PathEdit || drag_ == Drag::PathMarquee || drag_ == Drag::Shape || drag_ == Drag::ObjectSelect || drag_ == Drag::RedEye || drag_ == Drag::Zoom || pathLent_) && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape) {
        e->accept();
        return true;
    }
    // Suppr et Retour arrière effacent la règle, pas la sélection
    if (e->type() == QEvent::ShortcutOverride && tools_->tool == Tool::Ruler && ruler_ && drag_ == Drag::None && !isTransforming() && !isEditingText() &&
        !(static_cast<QKeyEvent*>(e)->modifiers() & ~Qt::KeypadModifier) &&
        (static_cast<QKeyEvent*>(e)->key() == Qt::Key_Delete || static_cast<QKeyEvent*>(e)->key() == Qt::Key_Backspace)) {
        e->accept();
        return true;
    }
    if (e->type() == QEvent::ShortcutOverride && outlineGesture_ && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape) {
        e->accept();
        return true;
    }
    if (e->type() == QEvent::ShortcutOverride && (polygon_ || draft_.isOpen() || !freeform_.empty())) {
        switch (static_cast<QKeyEvent*>(e)->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Escape:
        case Qt::Key_Backspace:
        case Qt::Key_Delete:
            e->accept();
            return true;
        default: break;
        }
    }
    // Suivre les touches sans attendre le prochain déplacement du pointeur. mods_ appartient
    // au geste de dessin et peut masquer Ctrl pendant un déplacement temporaire.
    switch (e->type()) {
    case QEvent::KeyPress:
    case QEvent::KeyRelease: {
        const auto* key = static_cast<QKeyEvent*>(e);
        hintMods_ = key->modifiers();
        const bool down = e->type() == QEvent::KeyPress;
        if (key->key() == Qt::Key_Shift) hintMods_.setFlag(Qt::ShiftModifier, down);
        if (key->key() == Qt::Key_Alt) hintMods_.setFlag(Qt::AltModifier, down);
        if (key->key() == Qt::Key_Control) hintMods_.setFlag(Qt::ControlModifier, down);
        break;
    }
    case QEvent::Enter:
    case QEvent::MouseMove:
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::TabletPress:
    case QEvent::TabletMove:
    case QEvent::TabletRelease:
        hintMods_ = static_cast<QInputEvent*>(e)->modifiers();
        break;
    case QEvent::Leave: break;
    default: return QWidget::event(e);
    }
    const bool handled = QWidget::event(e);
    emit infoHintChanged();
    return handled;
}

// La flèche noire déplace des composants entiers. Un point resté choisi avec la flèche blanche
// ne doit pas entraîner le reste du tracé. Comme après un glisser, une forme dynamique suit le tracé.
bool CanvasWidget::nudgeComponents(QPoint delta)
{
    img::Path* p = currentPath();
    if (!p || pathSel_.empty()) return false;
    if (tools_->tool == Tool::DirectSelection) {
        // Un segment seul ne choisit ses extrémités que pour le glisser. Les flèches visent les ancrages.
        if (pathSegment_) return true;
        const int active = session_->editedPath();
        if (active == Session::kLayerPath) {
            const auto* l = session_->doc().activeLayer();
            if (pathRefused() || !l || l->positionLocked() || l->pixelsLocked()) return true;
        }
        if (!liveShapeEditAllowed(tr("Sélection directe")) || p != currentPath() || pathSel_.empty()) return true;
        QString key = QStringLiteral("anchors/%1").arg(active);
        for (const auto& [si, ki] : pathSel_) {
            if (si < 0 || si >= int(p->subpaths.size()) || ki < 0 || ki >= int(p->subpaths[si].knots.size())) return true;
            key += QStringLiteral("/%1.%2").arg(si).arg(ki);
        }
        session_->nudge(key, nudgePause(), [&] {
            dropLiveShape();
            for (const auto& [si, ki] : pathSel_) {
                auto& knot = p->subpaths[si].knots[ki];
                for (auto* point : {&knot.anchor, &knot.in, &knot.out}) {
                    point->x += delta.x();
                    point->y += delta.y();
                }
            }
            session_->pathEdited(tr("Décaler le tracé"));
        });
        return true;
    }
    const auto parts = selectedComponents();
    QString key = QStringLiteral("path/%1").arg(session_->editedPath());
    size_t count = 0;
    for (int i : parts) {
        if (i < 0 || i >= int(p->subpaths.size())) return false;
        count += p->subpaths[static_cast<size_t>(i)].knots.size();
        key += QLatin1Char('/') + QString::number(i);
    }
    if (!count || count != pathSel_.size()) return false;
    session_->nudge(key, nudgePause(), [&] {
        for (int i : parts) img::moveSubpath(p->subpaths[static_cast<size_t>(i)], delta.x(), delta.y());
        session_->pathEdited(tr("Déplacer le tracé"));
    });
    return true;
}

// Le message d'un calque verrouillé qu'on a tiré ; les repères du geste restent dessous jusqu'à sa fermeture (PhotoCraft #19855)
void CanvasWidget::lockedAlert()
{
    auto* box = new QMessageBox(QMessageBox::Warning, tr("Imagine"), lockedWhy_, QMessageBox::Ok, this);
    box->setObjectName(QStringLiteral("lockedDrag"));
    box->setAttribute(Qt::WA_DeleteOnClose);
    connect(box, &QDialog::finished, this, [this] {
        if (drag_ != Drag::None) return;
        smartGuides_.clear();
        smartGaps_.clear();
        alignedBoards_.clear();
        update();
    });
    box->open();
    update();
}

void CanvasWidget::nudgeLayer(int dx, int dy, bool duplicate, bool copied)
{
    if (const img::Layer* l = session_->doc().activeLayer();
        l && session_->moveLocked(session_->doc().active()) && !moveTakesPixels()) {
        const QString why = tr("Impossible de déplacer le calque : sa position est verrouillée.");
        // Un seul calque, sans sélection : une alerte, qu'un second appui ne double pas (PhotoCraft #18130)
        if (session_->doc().selectedLayers().size() == 1 && !session_->doc().hasSelection()) {
            if (findChild<QMessageBox*>(QStringLiteral("lockedNudge"))) return;
            auto* box = new QMessageBox(QMessageBox::Warning, tr("Imagine"), why, QMessageBox::Ok, this);
            box->setObjectName(QStringLiteral("lockedNudge"));
            box->setAttribute(Qt::WA_DeleteOnClose);
            box->open();
        } else emit message(why);
        return;
    }
    img::Layer* layer = session_->doc().activeLayer();
    if (!layer || drag_ != Drag::None) return;
    if ((moveTakesPixels() || session_->doc().selectedLayers().size() < 2) && !session_->doc().shown(session_->doc().active())) return; // PhotoCraft #18136
    if (const QString why = moveTakesPixels() ? QString() : session_->moveRefusal(); !why.isEmpty()) {
        emit message(why);
        return;
    }
    if (moveTakesPixels()) { // les pixels sélectionnés, comme dans Photoshop
        // La mise en mouvement actualise déjà la sélection. Elle fait partie du même appui.
        session_->nudge(QStringLiteral("pixels/%1").arg(layer->uid), nudgePause(), [&] {
            // Une copie laisse la pièce où elle est (PhotoCraft, float_selected)
            const bool resumed = !duplicate && session_->resumeMoveSelected(), copy = duplicate || (resumed && session_->floatingCopy());
            const QString error = resumed ? QString() : session_->beginMoveSelected(duplicate, session_->docColor(toRgba8(tools_->background)));
            if (!error.isEmpty()) {
                if (error == Session::emptyMoveWhy()) emit refused(error);
                else emit message(error);
                return;
            }
            session_->moveSelectedTo(dx, dy);
            session_->endMoveSelected();
            recordPiece({dx, dy}, copy, resumed);
        });
        return;
    }
    session_->nudge(QStringLiteral("layer/%1").arg(layer->uid), nudgePause(), [&] {
        session_->moveActiveLayerBy(dx, dy);
        // Seuls les déplacements aux flèches suivent l'option de l'engrenage (#18153, #18155).
        // L'historique nomme autrement les flèches et le glisser ; la copie d'Alt + flèche garde le nom du glisser (PhotoCraft #11383)
        session_->commitMove(copied ? tr("Déplacement") : tr("Décalage"), tools_->artboard.autoNest);
    });
    recordNudge({dx, dy}, 0);
}

void CanvasWidget::recordNudge(QPoint by, int flags) const
{
    recorder::add({.kind = recorder::Kind::Transform, .v = {100, 100, 0, double(by.x()), double(by.y()), double(flags)}}, recorder::Merge::Add);
}

CanvasWidget* CanvasWidget::viewUnder(QPointF at) const
{
    const auto viewOf = [](QWidget* w) {
        while (w && !qobject_cast<CanvasWidget*>(w)) w = w->parentWidget();
        return static_cast<CanvasWidget*>(w);
    };
    QWidget* const top = window();
    // Une autre fenêtre d'Imagine, à côté ou devant
    if (QWidget* over = QApplication::widgetAt(mapToGlobal(at.toPoint())); over && over->window() != top)
        if (CanvasWidget* c = viewOf(over)) return c;
    CanvasWidget* c = viewOf(top->childAt(mapTo(top, at.toPoint())));
    return c == this ? nullptr : c;
}

// Un prélèvement du geste en cours, vers le premier plan ou, Alt enfoncé à l'appui, l'arrière-plan
void CanvasWidget::pickStart(QPointF pos)
{
    pickAt_ = viewRotation().map(pos);
    CanvasWidget* other = tools_->tool == Tool::Eyedropper ? viewUnder(pickAt_) : nullptr; // Alt compris (PhotoCraft #28261)
    pickOther_ = other != nullptr;
    if (other) {
        const QPointF d = other->toDoc(other->unrotate(QPointF(other->mapFromGlobal(mapToGlobal(pickAt_.toPoint())))));
        const QPoint p(static_cast<int>(std::floor(d.x())), static_cast<int>(std::floor(d.y())));
        auto c = sampledIn(*other, p); // son masque visé aussi (PhotoCraft #19484)
        if (!c && !other->session_->docRect().contains(p)) c = pickShown();
        if (c) {
            picked_ = *c;
            emit colorPicked(*c, pickBackground_);
        }
    } else {
        pick(pos);
    }
    if (tools_->samplingRing) update();
}

std::optional<CanvasWidget::SamplingRing> CanvasWidget::samplingRing() const
{
    if (drag_ != Drag::Pick || !tools_->samplingRing || pickingShown_) return std::nullopt;
    const QColor before = pickBefore_[pickBackground_ ? 1 : 0];
    // Sans couleur sous le pointeur, l'anneau garde la dernière
    return SamplingRing{pickAt_, picked_.isValid() ? picked_ : before, before};
}

// Mesures de PhotoCraft (#27098) : la bande de couleur de 71 à 88,6 points, la bande grise jusqu'à 105,2 ; l'anneau s'arrête
// aux barres de défilement (#28260)
void CanvasWidget::paintSamplingRing(QPainter& p) const
{
    const auto ring = samplingRing();
    if (!ring) return;
    p.save();
    p.setClipRect(openArea().adjusted(extras_.rulers ? -16 : 0, extras_.rulers ? -16 : 0, 0, 0));
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    const QPointF c = ring->at - QPointF(.5, .5);
    const auto circle = [&](double r) { return QRectF(c.x() - r, c.y() - r, 2 * r, 2 * r); };
    const auto half = [&](double from) {
        QPainterPath path;
        path.arcMoveTo(circle(88.6), from);
        path.arcTo(circle(88.6), from, 180);
        path.arcTo(circle(71), from + 180, -180);
        path.closeSubpath();
        return path;
    };
    QPainterPath grey;
    grey.addEllipse(circle(105.2));
    grey.addEllipse(circle(88.6));
    p.fillPath(grey, QColor(127, 127, 127));
    p.setRenderHint(QPainter::Antialiasing, false); // pas de couture entre les deux moitiés
    p.fillPath(half(0), ring->color);
    p.fillPath(half(180), ring->before);
    p.restore();
}

// La couleur que montre la fenêtre sous le pointeur, hors de l'image : la zone de travail telle qu'elle est dessinée et,
// pour la Pipette elle-même, le reste de la fenêtre (PhotoCraft #11755, #28261) ; l'Alt d'un outil de peinture ne sort pas de
// la vue (#32951), et celui d'un outil de forme n'y prend rien
std::optional<QColor> CanvasWidget::pickShown()
{
    if (pickFill_ || (tools_->tool != Tool::Eyedropper && !openArea().contains(pickAt_))) return std::nullopt;
    return shownAt(pickAt_);
}

std::optional<QColor> CanvasWidget::shownAt(QPointF pos)
{
    QWidget* top = window();
    QPoint at = mapTo(top, QPoint(qFloor(pos.x()), qFloor(pos.y())));
    const CanvasWidget* other = viewUnder(pos); // peut-être dans une autre fenêtre d'Imagine
    if (const QWidget* over = other ? other : top->rect().contains(at) ? nullptr : QApplication::widgetAt(top->mapToGlobal(at)); over && over->window() != top)
        at = over->window()->mapFromGlobal(top->mapToGlobal(at)), top = over->window();
    if (!top->rect().contains(at)) return std::nullopt;
    QImage dot(1, 1, QImage::Format_RGB32);
    pickingShown_ = true; // sans l'anneau, qui couvrirait la couleur
    top->render(&dot, QPoint(), QRegion(QRect(at, QSize(1, 1))));
    pickingShown_ = false;
    return dot.pixelColor(0, 0);
}

std::optional<QColor> CanvasWidget::sampledIn(const CanvasWidget& view, QPoint d) const
{
    const Session& s = *view.session_;
    const Session::SampleBox box(tools_->eyedropperSize, view.shownZoom());
    // Les calques de « Échantillon », moyennés sur la « Taille » ; le masque visé se lit dans tous ces modes, avec tous les outils
    // (PhotoCraft #32942). Un calque de réglage ou de remplissage vise toujours le sien : il ne se lit que dans les modes « calque actif » (#32923)
    const img::SampleLayers from = tools_->eyedropperLayers;
    bool aimed = false;
    std::optional<QColor> c = s.pickChannel(d, box, from, aimed);
    if (aimed) return c;
    if (!s.activeIsAdjustment() || (tools_->tool == Tool::Eyedropper && (from == img::SampleLayers::Current || from == img::SampleLayers::CurrentAndBelow)))
        c = s.pickMask(d, tools_->eyedropperSize);
    return c ? c : s.pickColor(d, box, from);
}

void CanvasWidget::pick(QPointF pos)
{
    const QPoint d(static_cast<int>(std::floor(toDoc(pos).x())), static_cast<int>(std::floor(toDoc(pos).y())));
    std::optional<QColor> c = sampledIn(*this, d);
    if (!c && !session_->docRect().contains(d)) c = pickShown();
    if (!c) return;
    if (pickFill_) {
        // Un dégradé ou l'absence de fond cède la place à la couleur prélevée (PhotoCraft)
        tools_->shape.fill = *c;
        tools_->shape.fillPaint.reset();
        tools_->shape.noFill = false;
    }
    picked_ = *c;
    emit colorPicked(*c, pickBackground_);
}

std::optional<std::pair<int, int>> CanvasWidget::countAt(QPointF pos) const
{
    const auto& groups = session_->doc().countGroups;
    // Le curseur et le clic visent le repère visible le plus proche à huit points d'écran (#11773).
    // Afficher > Comptage change le dessin seul, la visibilité de chaque groupe change aussi la cible.
    std::optional<std::pair<int, int>> hit;
    double best = 8.0;
    for (size_t g = 0; g < groups.size(); ++g) {
        const auto& group = groups[g];
        if (!group.visible) continue;
        for (size_t i = 0; i < group.points.size(); ++i) {
            const auto& point = group.points[i];
            const double distance = QLineF(pos, fromDoc({point.x, point.y})).length();
            if (distance > best || (hit && distance == best)) continue;
            best = distance;
            hit = std::pair{static_cast<int>(g), static_cast<int>(i)};
        }
    }
    return hit;
}

// Outil Comptage : un point de la couleur du groupe et son numéro, aux tailles du groupe (pixels d'écran)
void CanvasWidget::paintCounts(QPainter& p)
{
    const auto& groups = session_->doc().countGroups;
    if (groups.empty() || !showCounts_) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    for (const img::CountGroup& g : groups) {
        if (!g.visible) continue;
        const QColor color(g.color.r, g.color.g, g.color.b); // au-delà du blanc : la couleur montrée
        QFont f = p.font();
        f.setPixelSize(g.labelSize);
        p.setFont(f);
        const double radius = 1.0 + g.markerSize;
        const double descent = QFontMetricsF(f, p.device()).descent();
        for (size_t i = 0; i < g.points.size(); ++i) {
            const QPointF c = fromDoc(QPointF(g.points[i].x, g.points[i].y));
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawEllipse(c, radius, radius);
            const QPointF at = c + QPointF(radius + 2, -1 - descent);
            const QString number = QString::number(i + 1);
            p.setPen(color); // la couleur du groupe, sans ombre (PhotoCraft #33359)
            p.drawText(at, number);
        }
    }
    p.restore();
}

// L'icône d'une note : 16 × 20 pixels d'écran, coin haut gauche sur la position de la note (comme PhotoCraft)
static constexpr double kNoteIcon = 20; // côté de l'icône d'une note à toute échelle, son coin haut gauche sur la position (PhotoCraft #11794)

int CanvasWidget::noteAt(QPointF pos) const
{
    if (!showNotes_) return -1;
    const auto& notes = session_->doc().notes;
    for (int i = static_cast<int>(notes.size()) - 1; i >= 0; --i) {
        const QPointF c = fromDoc(QPointF(notes[static_cast<size_t>(i)].position.x, notes[static_cast<size_t>(i)].position.y));
        if (QRectF(c, QSizeF(kNoteIcon, kNoteIcon)).contains(pos)) return i;
    }
    return -1;
}

void CanvasWidget::paintNotes(QPainter& p)
{
    const auto& notes = session_->doc().notes;
    if (notes.empty() || !showNotes_) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const int selected = session_->selectedNote();
    for (int i = 0; i < static_cast<int>(notes.size()); ++i) {
        const img::Note& n = notes[static_cast<size_t>(i)];
        // Une feuille de la couleur de la note, son ombre et son coin bas droit replié. La note ouverte montre du texte et un crayon
        const QRectF r(fromDoc(QPointF(n.position.x, n.position.y)), QSizeF(kNoteIcon, kNoteIcon));
        constexpr double fold = 6;
        const QPointF right(r.right(), r.bottom() - fold), bottom(r.right() - fold, r.bottom());
        const QPolygonF sheet({r.topLeft(), r.topRight(), right, bottom, r.bottomLeft()});
        const QColor color(n.color.r, n.color.g, n.color.b);
        const QPen edge(QColor(0, 0, 0, 220), 1);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 70));
        p.drawPolygon(sheet.translated(1, 2));
        p.setPen(edge);
        p.setBrush(color);
        p.drawPolygon(sheet);
        p.setBrush(QColor(color.red() * 3 / 4, color.green() * 3 / 4, color.blue() * 3 / 4));
        p.drawPolygon(QPolygonF({bottom, QPointF(bottom.x(), right.y()), right}));
        if (i != selected) continue;
        p.setPen(QPen(QColor(0, 0, 0, 200), 1));
        for (int k = 0; k < 3; ++k) {
            const QPointF from = r.topLeft() + QPointF(4, 6 + 3.5 * k);
            p.drawLine(from, from + QPointF(9 - 2 * k, 0));
        }
        // Le crayon : sa pointe dans la feuille, son bout au-delà du coin haut droit
        const QPointF along(M_SQRT1_2, -M_SQRT1_2), side = QPointF(M_SQRT1_2, M_SQRT1_2) * 2, tip = r.topLeft() + QPointF(9, 14);
        const QPointF wood = tip + along * 4.5, end = tip + along * 20;
        p.setPen(QPen(QColor(255, 255, 255, 200), 1));
        p.setBrush(Qt::black);
        p.drawPolygon(QPolygonF({tip, wood - side, end - side, end + side, wood + side}));
    }
    p.restore();
}

int CanvasWidget::samplerAt(QPointF pos) const
{
    const auto& points = session_->samplers();
    for (int i = static_cast<int>(points.size()) - 1; i >= 0; --i) {
        const QPointF c = fromDoc(QPointF(points[static_cast<size_t>(i)]) + QPointF(0.5, 0.5));
        if (std::hypot(c.x() - pos.x(), c.y() - pos.y()) <= 7) return i;
    }
    return -1;
}

// Échantillons : une cible (cercle et croix) et son numéro, comme dans Photoshop
void CanvasWidget::paintSamplers(QPainter& p)
{
    const auto& points = session_->samplers();
    if (points.empty() || tools_->hideColorSamplers || !extras_.samplers) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    QFont f = p.font();
    f.setPixelSize(10);
    p.setFont(f);
    for (size_t i = 0; i < points.size(); ++i) {
        const QPointF c = fromDoc(QPointF(points[i]) + QPointF(0.5, 0.5));
        for (const auto& [color, width] : {std::pair{QColor(255, 255, 255, 200), 3.0}, std::pair{QColor(0, 0, 0), 1.0}}) {
            p.setPen(QPen(color, width));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(c, 4.5, 4.5);
            p.drawLine(c + QPointF(-8, 0), c + QPointF(-2, 0));
            p.drawLine(c + QPointF(2, 0), c + QPointF(8, 0));
            p.drawLine(c + QPointF(0, -8), c + QPointF(0, -2));
            p.drawLine(c + QPointF(0, 2), c + QPointF(0, 8));
        }
        const QString n = QString::number(i + 1);
        p.setPen(QColor(255, 255, 255, 220));
        p.drawText(c + QPointF(6, 13), n);
        p.setPen(Qt::black);
        p.drawText(c + QPointF(5, 12), n);
    }
    p.restore();
}

void CanvasWidget::mousePressEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton && drag_ == Drag::None && !spaceDown_ && compareLineAt(e->position())) {
        compareDrag_ = compare_->focus = true;
        update();
        return;
    }
    if (compare_ && std::exchange(compare_->focus, false)) update();
    if (penDown_) {
        // Le stylet dessine : le bouton de son corps n'interrompt rien ; une vraie souris finit un trait dont le relâchement
        // s'est perdu (stylet éloigné pendant qu'une boîte s'ouvrait)
        if (drag_ != Drag::None && e->pointerType() == QPointingDevice::PointerType::Pen) return;
        penDown_ = false;
        if (drag_ != Drag::None) pointerRelease();
    }
    if (e->button() == Qt::RightButton && !freeform_.empty() && drag_ == Drag::None) {
        retractFreeform();
        return;
    }
    // Clic droit entre deux clics : le dernier sommet s'en va, sans menu ; du Lasso, seulement un sommet cliqué (PhotoCraft)
    draftRetracted_ = e->button() == Qt::RightButton && draft_.betweenClicks();
    if (draftRetracted_) {
        draftStep(draft_.retractClicked());
        return;
    }
    if (e->button() == Qt::RightButton && e->modifiers() == Qt::NoModifier && gradientDrawRight()) return; // #18703
    clickStamp_ = e->timestamp();
    pointerPress(unrotate(e->position()), 1.0, e->button(), e->modifiers(), false);
}

void CanvasWidget::contextMenuEvent(QContextMenuEvent* e)
{
    if (drag_ != Drag::None || !freeform_.empty() || std::exchange(draftRetracted_, false)) return; // pas pendant un glisser ou un tracé à main levée
    if (const int r = rulerAt(unrotate(QPointF(e->pos())))) {
        if (r != 3) emit rulerMenuRequested(e->globalPos()); // clic droit sur une règle : son unité ; rien sur le coin (PhotoCraft #19590)
        e->accept();
        return;
    }
    if (tools_->tool == Tool::Move && (e->modifiers() & Qt::AltModifier) && !isTransforming() && !spaceDown_) {
        // Alt + clic droit : le calque le plus haut sous le pointeur, sans menu, même dans un groupe (PhotoCraft)
        const QPointF d = toDoc(unrotate(QPointF(e->pos())));
        const int hit = session_->layerAt(QPoint(static_cast<int>(std::floor(d.x())), static_cast<int>(std::floor(d.y()))), false);
        const auto before = recorder::picked(session_->doc());
        // Ses groupes fermés ne s'ouvrent que si « Développer le groupe de calques au clic » est coché (PhotoCraft 843480624e)
        if (hit >= 0) {
            if (hit == session_->doc().activeOrNone()) session_->setLayerSelection({hit}, hit); // lui seul
            else session_->setActiveLayer(hit, tools_->move.expandGroup);
            if (!refuseHiddenPick || !refuseHiddenPick()) emit activeLayerRevealed(tools_->move.expandGroup);
        }
        recorder::selection(session_->doc(), before);
        e->accept();
        return;
    }
    if (e->reason() == QContextMenuEvent::Mouse && rightTaken_) { // l'appui a réglé la forme ou choisi une couleur
        e->accept();
        return;
    }
    // Loin de la boîte, le clic droit valide aussi, sans menu ; le cadre de l'outil Image garde le sien (PhotoCraft #16729)
    if (const TransformState& t = tools_->transform; e->reason() == QContextMenuEvent::Mouse && isTransforming() && !frameTransform_ && !t.warp && !t.contentAware &&
                                                     !t.puppet && !t.perspective && !nearTransform(unrotate(QPointF(e->pos())))) {
        applyTransform();
        e->accept();
        return;
    }
    menuModifiers = e->reason() == QContextMenuEvent::Mouse ? e->modifiers() : Qt::KeyboardModifiers();
    // Pas de menu sur un contour magnétique en cours, qui reste ouvert (PhotoCraft #11689)
    if (!magnetic_ || polygonTool_ != Tool::MagneticLasso || menuPicksLayers())
        emit contextMenuRequested(toDoc(unrotate(QPointF(e->pos()))), e->globalPos());
    menuModifiers = Qt::NoModifier;
    e->accept();
}

// Une souris rapide envoie jusqu'à 1000 mouvements par seconde. Lire l'image pour le panneau Infos à chacun mettait le
// trait en retard : au plus une lecture toutes les 30 ms, la dernière position toujours lue.
void CanvasWidget::reportHover(QPointF pos)
{
    hoverAt_ = pos;
    if (hoverTimer_.isActive()) return;
    if (const qint64 since = hoverClock_.isValid() ? hoverClock_.elapsed() : kHoverMs; since < kHoverMs) {
        hoverTimer_.start(static_cast<int>(kHoverMs - since));
        return;
    }
    hoverClock_.start();
    emit hoverChanged(toDoc(unrotate(hoverAt_)));
}

void CanvasWidget::mouseMoveEvent(QMouseEvent* e)
{
    if (compareDrag_)
        return setComparePosition(compare_ && compare_->view == CompareView::TopBottom ? e->position().y() / std::max(height(), 1) : e->position().x() / std::max(width(), 1));
    if (penDown_ && drag_ != Drag::None) return; // une souris bousculée ne dévie pas le trait du stylet
    if (dragLeaves(e->globalPosition(), false, e->modifiers())) return;
    // Le survol d'un stylet arrive aussi en souris (tabletEvent) : elle garde alors sa pose
    if (e->pointerType() != QPointingDevice::PointerType::Pen && e->pointerType() != QPointingDevice::PointerType::Eraser) ringPose_ = {};
    eventStamp_ = e->timestamp();
    pointerMove(unrotate(e->position()), 1.0, e->modifiers());
    eventStamp_ = 0;
    reportHover(e->position());
}

void CanvasWidget::mouseDoubleClickEvent(QMouseEvent* e)
{
    clickStamp_ = e->timestamp();
    if (!doubleClick(unrotate(e->position()), e->button(), e->modifiers())) mousePressEvent(e);
}

bool CanvasWidget::doubleClick(QPointF pos, Qt::MouseButton button, Qt::KeyboardModifiers mods)
{
    // Le coin des règles : le point zéro revient en haut à gauche de l'image (PhotoCraft #2955)
    if (button == Qt::LeftButton && !spaceDown_ && rulerAt(pos) == 3) {
        drag_ = Drag::None;
        session_->setRulerZero({});
        updateCursorShape();
        update();
        return true;
    }
    // Une règle : ses préférences ; ce qui tient la vue garde le clic, qui pose un repère (PhotoCraft #26002)
    if (const int r = rulerAt(pos); button == Qt::LeftButton && !spaceDown_ && (r == 1 || r == 2) && !text_ && !isTransforming() && !isPuppetWarping() && !isPerspectiveWarping() &&
                                    !camBox_ && !editBox_ && !cropPending() && !pquad_ && pclicks_.empty() && removeWaiting_.empty()) {
        drag_ = Drag::None;
        emit rulerPreferencesRequested();
        return true;
    }
    if (button == Qt::LeftButton && text_) {
        selectTextRun(pos, textClick(pos, true));
        return true;
    }
    if (button == Qt::LeftButton && tools_->tool == Tool::Frame && !isTransforming() && frameDoubleClick(pos)) return true;
    if (button == Qt::LeftButton && sliceDoubleClick(pos)) return true;
    if (button == Qt::LeftButton && tools_->tool == Tool::Gradient && mods == Qt::NoModifier && liveDoubleClick(pos)) return true;
    // Outil Déplacement : un double-clic sur un texte le reprend en saisie, comme dans Photoshop
    if (button == Qt::LeftButton && tools_->tool == Tool::Move && !isTransforming()) {
        const QPointF d = toDoc(pos);
        if (const int i = textLayerAt(d); i >= 0) {
            drag_ = Drag::None;
            emit editTextRequested(i, d);
            return true;
        }
    }
    if (isPuppetWarping() || isPerspectiveWarping()) { // un double-clic est un clic de plus (Photoshop ne valide pas)
        pointerPress(pos, 1.0, button, mods, false);
        return true;
    }
    if (button == Qt::LeftButton && camBox_ && contentMovePartAt(pos) == TransformMove) {
        drag_ = Drag::None; // double-clic dans la boîte de Transformer en cas de dépôt : valider
        commitContentMoveBox();
        return true;
    }
    if (button == Qt::LeftButton && isTransforming() && transformPartAt(pos) == TransformMove) {
        drag_ = Drag::None; // double-clic dans la boîte : valider
        applyTransform();
        return true;
    }
    if (button == Qt::LeftButton && tools_->tool == Tool::PerspectiveCrop && pquad_ && perspectivePartAt(pos) == PerspectiveMove) {
        drag_ = Drag::None;
        commitCrop(); // double-clic dans le quadrilatère : valider
        return true;
    }
    if (button == Qt::LeftButton && tools_->tool == Tool::Crop && cropPartAt(pos) == CropMove) {
        drag_ = Drag::None; // le premier clic avait commencé un déplacement du cadre
        commitCrop();       // double-clic dans le cadre : valider
        return true;
    }
    if (button == Qt::LeftButton && !freeform_.empty()) {
        finishFreeform();
        return true;
    }
    if (button == Qt::LeftButton && tools_->tool == Tool::CurvaturePen && !isTransforming() && showTargetPath_ &&
        !(mods & Qt::ControlModifier)) {
        const auto g = pathHit(pos, false);
        const bool drawing = g.sub == penSub_ && penSub_ >= 0;
        // D'un tracé repris, seul le bout se convertit
        if (g.part == 0 && drawing && g.knot + 1 < static_cast<int>(penKept_)) return true;
        if (g.part == 0) {
            const QString label = tr("Convertir le point d'ancrage");
            if (!liveShapeEditAllowed(label)) return true;
            auto* path = currentPath();
            if (!path || g.sub >= static_cast<int>(path->subpaths.size())) return true;
            auto& sp = path->subpaths[static_cast<size_t>(g.sub)];
            if (g.knot >= static_cast<int>(sp.knots.size())) return true;
            dropLiveShape();
            auto& k = sp.knots[static_cast<size_t>(g.knot)];
            if (k.smooth) k = img::Knot::corner(k.anchor.x, k.anchor.y);
            else k.smooth = true;
            updateCurvature(sp, drawing ? penKept_ : 0);
            pathSel_ = {{g.sub, g.knot}};
            drag_ = Drag::None;
            session_->pathEdited(label);
            emit pathSelectionChanged();
            update();
            return true;
        }
    }
    // Le premier clic du double-clic a déjà posé le sommet
    if (button != Qt::LeftButton || !polygon_) return false;
    closePolygon(mods & Qt::AltModifier);
    return true;
}

void CanvasWidget::mouseReleaseEvent(QMouseEvent* e)
{
    // Conversion de point : tirer une tangente d'une forme verrouillée est refusé, un clic ne dit rien (PhotoCraft #33383)
    if (const auto pull = std::exchange(lockedPull_, std::nullopt); pull && QLineF(*pull, unrotate(e->position())).length() >= 4)
        refuse(Tool::ConvertPoint, Refusal::Locked);
    textLive_ = e->modifiers();
    if (compareDrag_ && e->button() == Qt::LeftButton) {
        compareDrag_ = false;
        return;
    }
    if (penDown_ && drag_ != Drag::None) return;
    if (e->button() == Qt::LeftButton && dragLeaves(e->globalPosition(), true, e->modifiers())) return;
    releaseAt(unrotate(e->position()), e->button(), e->buttons(), e->modifiers());
}

void CanvasWidget::releaseAt(QPointF at, Qt::MouseButton button, Qt::MouseButtons buttons, Qt::KeyboardModifiers mods)
{
    const auto forget = qScopeGuard([this] { pixelFrames_.clear(); });
    if (buttons == Qt::NoButton && (drag_ == Drag::FrameEdit || frameTransform_)) {
        if (drag_ == Drag::FrameEdit) frameDrag(at, mods);
        else dragTransform(toDoc(at), mods);
    }
    if (drag_ == Drag::Artboard && buttons == Qt::NoButton) {
        lastPos_ = at;
        artboardDrag(lastPos_, mods);
    }
    if (drag_ == Drag::Perspective && buttons == Qt::NoButton) {
        const QPointF to = toDoc(at);
        if (to != pressDoc_ || pquadPart_ == -2 || lastPos_ != fromDoc(pressDoc_)) dragPerspective(to, mods);
    }
    if (drag_ == Drag::Puppet && buttons == Qt::NoButton) {
        if (at != lastPos_) puppetMove(at, mods);
    }
    if (magnetic_ && button == Qt::LeftButton) magneticRelease(at, mods);
    if (drag_ == Drag::Freeform && buttons == Qt::NoButton) pathDrag(toDoc(at), mods);
    if (drag_ == Drag::Count && buttons == Qt::NoButton) lastPos_ = at;
    // Lâchée au-delà du bord, la Pipette fait défiler un dernier pas (PhotoCraft #17713)
    if (drag_ == Drag::Pick && buttons == Qt::NoButton && !QRectF({}, insideBars()).contains(viewRotation().map(at))) pointerMove(at, pressure_, mods);
    if (drag_ == Drag::SelectBrush && buttons == Qt::NoButton) {
        const auto end = toDoc(at);
        if (path_.empty() || path_.back() != end) addSelectionDab(end);
    }
    if (drag_ == Drag::Quick && buttons == Qt::NoButton) {
        const auto end = toDoc(at);
        if (path_.empty() || path_.back() != end) path_.push_back(end);
    }
    if (drag_ == Drag::Lasso && draft_.isOpen()) currentDoc_ = toDoc(at); // le sommet se pose ici
    mods_ = mods; // Alt au relâchement du lasso
    const bool sampled = eyedropperHeld(), ring = drag_ == Drag::Pick;
    if (buttons == Qt::NoButton) pointerRelease();
    if (buttons == Qt::NoButton) activatingPress_ = false;
    if (buttons == Qt::NoButton && std::exchange(pickOther_, false)) update();
    if (ring && drag_ != Drag::Pick) update(); // l'anneau s'en va
    if (sampled && !eyedropperHeld()) emit hoverChanged(toDoc(at));
}

void CanvasWidget::showSymmetryAlert()
{
    if (QSettings().value(QStringLiteral("symmetry/skipUnsupportedTool")).toBool()) return;
    tools_->mixerSymmetryWarned = true;
    // Premier tampon du Pinceau mélangeur (PhotoCraft #17385, #21614). L'alerte laisse passer
    // les mouvements et le relâchement, sans interrompre le trait par une boucle modale.
    auto* box = new QMessageBox(QMessageBox::Warning, tr("Imagine"),
                                tr("La symétrie et l'aperçu du motif ne sont pas pris en charge avec cet outil. Le tracé de symétrie est "
                                   "masqué avec les outils non pris en charge. Le mode Aperçu du motif n'effectue pas de bouclage avec les "
                                   "outils non pris en charge."),
                                QMessageBox::Ok, this);
    auto* skip = new QCheckBox(tr("Ne plus afficher"));
    box->setCheckBox(skip);
    box->setObjectName(QStringLiteral("symmetryUnsupported"));
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setAttribute(Qt::WA_ShowWithoutActivating);
    box->setWindowModality(Qt::NonModal);
    box->setWindowFlags(box->windowFlags() | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus);
    connect(box, &QDialog::finished, box, [skip] {
        if (skip->isChecked()) QSettings().setValue(QStringLiteral("symmetry/skipUnsupportedTool"), true);
    });
    symmetryAlert_ = box;
    box->show();
}

// Pression du stylet après la courbe des Préférences ; sans la pression, il peint comme une souris
double CanvasWidget::penPressure(double measured) const
{
    if (!tools_->tabletPressure || !std::isfinite(measured)) return 1;
    const float p = std::clamp(static_cast<float>(measured), 0.0f, 1.0f);
    return tools_->pressureCurve.linear() ? p : tools_->pressureCurve.eval(p);
}

// Changer d'outil valide une saisie, un cadre ou un contour en cours : le bout du stylet attend alors
bool CanvasWidget::penCanFlip() const
{
    return drag_ == Drag::None && !isTransforming() && !isPuppetWarping() && !isPerspectiveWarping() && !text_ && !polygon_ && !draft_.isOpen() &&
           freeform_.empty() && !camBox_ && !editBox_ && !cropPending() && !pquad_;
}

// Le bout gomme choisit la Gomme et la pointe rend l'outil d'avant ; chaque retournement compte une fois (PhotoCraft,
// sync_eraser_tool)
void CanvasWidget::penFlip(bool eraser)
{
    if (tools_->penEraser == eraser || !penCanFlip()) return;
    tools_->penEraser = eraser;
    emit penEndChanged(eraser);
}

// Le trait recommence des pixels d'avant l'appui : un seul tampon, à la pression la plus forte
void CanvasWidget::repaintTap(const PenTap& tap)
{
    img::Plane* target = session_->paintTarget();
    img::Layer* layer = session_->doc().activeLayer();
    if (!target || !layer) return;
    airTimer_.stop();
    healPreview_.stop();
    stroke_.reset();
    jointStrokes_.clear();
    retouch_.reset();
    heal_.reset();
    mixer_.reset();
    mixerLate_.clear();
    if (tap.load) tools_->mixerState = *tap.load;
    // Les tuiles que le premier tampon a changées
    QRect changed;
    for (const auto& [key, tile] : target->pixels.tiles()) {
        const auto it = tap.before.tiles().find(key);
        if (it != tap.before.tiles().end() && it->second == tile) continue;
        const int tx = img::tileKeyX(key), ty = img::tileKeyY(key);
        changed |= QRect(target->x + tx * img::kTile, target->y + ty * img::kTile, img::kTile, img::kTile);
    }
    target->pixels = tap.before;
    for (const auto& [k, pixels] : tap.joint) session_->doc().channels[static_cast<size_t>(k)].plane.pixels = pixels;
    inkReplay_ = session_->allInks();
    if (!changed.isEmpty()) session_->notifyPixels(changed);
    const QScopedValueRollback<img::PenPose> pose(pose_, tap.pose);
    const QScopedValueRollback seed(playedSeed_, std::optional(strokeSeed_));
    if (tape_ && !tape_->empty()) tape_->front().pressure = static_cast<float>(tap.peak);
    drag_ = Drag::None;
    beginPaint(layer, tap.at, tap.peak, tap.mods, tap.eraser);
}

// Échap pendant un trait que PhotoCraft ne garde pas (stylet, aérographe, Gomme, retouches, duplication, Pinceau mélangeur…) :
// le document, l'outil et le départ du Maj + clic redeviennent ce qu'ils étaient avant l'appui
void CanvasWidget::cancelStroke()
{
    const auto erase = qScopeGuard([self = QPointer(this)] { if (self && self->tools_->heldErase != self->eraseHeld_) self->holdErase(self->eraseHeld_); });
    drag_ = Drag::None;
    for (QTimer* timer : {&airTimer_, &artTimer_, &smoothTimer_, &tailTimer_, &healPreview_}) timer->stop();
    smoother_.reset();
    mirrorSmoother_.reset();
    underTail_.reset();
    tail_ = {};
    mixerWaits_ = false;
    mixerLate_.clear();
    mixer_.reset();
    mixerSample_.reset();
    art_.reset();
    artHold_.reset();
    indexedSource_.reset();
    stroke_.reset();
    jointStrokes_.clear();
    retouch_.reset();
    const bool removing = heal_ && heal_->remove; // Retirer n'a rien peint ; ses traits en attente restent
    heal_.reset();
    penTap_.reset();
    tape_.reset();
    if (auto undo = std::exchange(strokeUndo_, std::nullopt)) {
        if (!removing) session_->restoreStroke(std::move(undo->mark));
        strokeEnd_ = undo->end;
        strokeStepsBack_ = undo->stepsBack;
        strokeBreaks_ = undo->breaks;
        autoEraseChain_ = undo->chain;
        if (undo->load) tools_->mixerState = std::move(*undo->load);
        tools_->clone.slot().offset = undo->cloneOffset;
        tools_->heal.offset = undo->healOffset;
    }
    if (cloneOffset_) emit cloneSourceChanged();
    cloneOffset_.reset();
    session_->holdHeals(false); // ceux d'avant prennent leur place
    settleSymmetryAlert();
    updateCursorShape();
    update();
    emit toolOptionsChanged();
}

// Fin d'un trait au stylet. Qt donne la position du relâchement sans mouvement avant lui : le trait va jusque-là, à la
// pression du dernier point, celle du relâchement étant déjà nulle (PhotoCraft)
void CanvasWidget::penStrokeEnd(QPointF pos, Qt::KeyboardModifiers mods)
{
    double pressure = pressure_;
    const auto tap = std::exchange(penTap_, std::nullopt);
    if (tap) {
        pressure = tap->peak;
        if (tap->peak > tap->pressure) repaintTap(*tap);
    }
    const bool still = tap && (toDoc(pos) - strokeLast_).manhattanLength() <= 0.25;
    if (drag_ == Drag::Paint && toDoc(pos) != strokeLast_) pointerMove(pos, pressure, mods);
    if (still && strokeEnd_) strokeEnd_->tapEnd = tap->settled();
}

void CanvasWidget::PenTap::read(double p)
{
    const qint64 now = clock.elapsed();
    recent.emplace_back(now, p);
    const auto kept = std::ranges::find_if(recent, [now](const auto& r) { return r.first > now - 100; });
    if (kept - recent.begin() > 1) recent.erase(recent.begin(), kept - 1);
}

double CanvasWidget::PenTap::settled() const
{
    const qint64 since = clock.elapsed() - 100;
    double best = 0;
    for (size_t i = 0; i < recent.size(); ++i)
        if (i + 1 == recent.size() || recent[i + 1].first > since) best = std::max(best, recent[i].second);
    return best;
}

void CanvasWidget::tabletEvent(QTabletEvent* e)
{
    // Événement accepté : Qt n'envoie alors pas la souris équivalente. Il l'envoie pour un évènement refusé.
    const bool eraser = e->pointerType() == QPointingDevice::PointerType::Eraser;
    const Qt::MouseButton button = e->button();
    const bool barrel = button != Qt::NoButton && button != Qt::LeftButton;
    if (!std::exchange(tools_->penSeen, true)) emit brushResized(); // l'aperçu de Paramètres de forme en dépend
    // Inclinaison et rotation du corps du stylet ; le curseur d'un aérographe vaut la molette (0 à 1), 1 sans curseur
    img::PenPose measured;
    if (tools_->tabletPressure) {
        const auto axis = [](double v) { return std::isfinite(v) ? static_cast<float>(std::clamp(v, -90.0, 90.0)) : 0.0f; };
        const auto has = [e](QInputDevice::Capability c) { return e->pointingDevice() && e->pointingDevice()->capabilities().testFlag(c); };
        measured = {axis(e->xTilt()), axis(e->yTilt()), std::isfinite(e->rotation()) ? static_cast<float>(e->rotation()) : 0.0f, 1, true};
        measured.rotates = measured.rotation != 0 || has(QInputDevice::Capability::Rotation);
        if (has(QInputDevice::Capability::TangentialPressure) && std::isfinite(e->tangentialPressure()))
            measured.wheel = std::clamp((static_cast<float>(e->tangentialPressure()) + 1) / 2, 0.0f, 1.0f);
    }
    ringPose_ = measured;
    if (e->type() == QEvent::TabletMove && e->buttons() == Qt::NoButton) {
        // Survol : la souris équivalente fait entrer et sortir le pointeur des vues et des panneaux, montre la forme et les
        // cibles des outils. Accepté, la vue n'apprenait jamais que le stylet était sur elle.
        if (penDown_) { // la pointe s'est levée sans que son relâchement arrive
            penTap_.reset();
            if (drag_ != Drag::None) releaseAt(lastPos_, Qt::LeftButton, Qt::NoButton, e->modifiers());
            penDown_ = false;
        }
        penFlip(eraser);
        e->ignore();
        return;
    }
    // Bouton du corps : clic droit (menus, réglage de la forme) ou du milieu, comme la souris. Tenu en l'air, ses mouvements aussi :
    // avec Alt, glisser change la taille de la forme (PhotoCraft #24831)
    if (barrel || (e->type() == QEvent::TabletMove && !penDown_ && !(e->buttons() & Qt::LeftButton))) {
        e->ignore();
        return;
    }
    const QScopedValueRollback<bool> pen(pen_, true);
    const QScopedValueRollback<img::PenPose> pose(pose_, measured);
    const QPointF pos = unrotate(e->position());
    const double pressure = penPressure(e->pressure());
    switch (e->type()) {
    case QEvent::TabletPress: {
        setFocus();
        penTap_.reset();
        if (std::exchange(penDown_, false) && drag_ != Drag::None) pointerRelease(); // le relâchement d'avant s'est perdu
        if (drag_ != Drag::None) break; // la souris dessine
        penFlip(eraser);
        penDown_ = true;
        // Double-clic : même délai qu'à la souris, et plus de jeu, une pointe ne se repose jamais au même endroit
        const auto last = std::exchange(penClick_, e->timestamp() ? std::optional(PenClick{static_cast<ulong>(e->timestamp()), e->position()}) : std::nullopt);
        const auto* hints = QGuiApplication::styleHints();
        if (last && e->timestamp() - last->time < static_cast<quint64>(hints->mouseDoubleClickInterval()) &&
            QLineF(last->at, e->position()).length() <= std::max(hints->mouseDoubleClickDistance(), 6)) {
            penClick_.reset();
            if (doubleClick(pos, Qt::LeftButton, e->modifiers())) break;
        }
        pressure_ = pressure;
        pointerPress(pos, pressure, Qt::LeftButton, e->modifiers(), eraser && tools_->tool != Tool::Eraser);
        break;
    }
    case QEvent::TabletMove:
        if ((!penDown_ && drag_ != Drag::None) || dragLeaves(e->globalPosition(), false, e->modifiers())) break;
        eventStamp_ = e->timestamp();
        pointerMove(pos, drag_ == Drag::Paint || magnetic_ ? pressure : 1.0, e->modifiers());
        eventStamp_ = 0;
        reportHover(e->position());
        break;
    case QEvent::TabletRelease:
        if ((!penDown_ && drag_ != Drag::None) || dragLeaves(e->globalPosition(), true, e->modifiers())) break;
        if (drag_ == Drag::Paint) penStrokeEnd(pos, e->modifiers());
        penTap_.reset();
        // Le bouton du corps peut rester enfoncé : la pointe levée finit le geste
        releaseAt(pos, Qt::LeftButton, Qt::NoButton, e->modifiers());
        penDown_ = false;
        break;
    default:
        break;
    }
    e->accept();
}

// Entrée ouvre les paramètres prédéfinis dans les deux modes, hors tracé et hors ligne active (#17545).
bool CanvasWidget::gradientPickerKey(const QKeyEvent* e) const
{
    return tools_->tool == Tool::Gradient && (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) &&
           !(e->modifiers() & ~Qt::KeypadModifier) && drag_ == Drag::None && !isTransforming() && liveGradientLayer() < 0 &&
           !QApplication::activeModalWidget() && !QApplication::activePopupWidget();
}

void CanvasWidget::selectionBrushModifier(int key, bool down)
{
    if (tools_->tool == Tool::CloneStamp && (key == Qt::Key_Alt || key == Qt::Key_Shift || key == Qt::Key_Control)) {
        const bool was = cloneOverlayHeld();
        mods_.setFlag(key == Qt::Key_Alt ? Qt::AltModifier : key == Qt::Key_Shift ? Qt::ShiftModifier : Qt::ControlModifier, down);
        if (cloneOverlayHeld() != was) update();
        return;
    }
    if (tools_->tool != Tool::QuickSelection && tools_->tool != Tool::SelectionBrush) return;
    if (key != Qt::Key_Alt && key != Qt::Key_Shift && key != Qt::Key_Control) return;
    mods_.setFlag(key == Qt::Key_Alt ? Qt::AltModifier : key == Qt::Key_Shift ? Qt::ShiftModifier : Qt::ControlModifier, down);
    syncQuickCursor();
    updateBrushOutline(lastPos_);
}

// La touche à gauche du 1, tenue avec le Pinceau ou le Crayon : le trait efface avec la forme de l'outil (PhotoCraft #3439)
bool CanvasWidget::eraseKey(const QKeyEvent& e) const
{
    return (e.key() == Qt::Key_QuoteLeft || e.key() == Qt::Key_AsciiTilde || e.key() == Qt::Key_twosuperior) &&
           (tools_->tool == Tool::Brush || tools_->tool == Tool::Pencil) && !(e.modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));
}

void CanvasWidget::holdErase(bool held)
{
    eraseHeld_ = held;
    if (drag_ == Drag::Paint || tools_->heldErase == held) return; // un trait commencé reste ce qu'il est
    tools_->heldErase = held;
    emit toolOptionsChanged(); // Mode montre Effacer
    update();
}

void CanvasWidget::keyPressEvent(QKeyEvent* e)
{
    endFlick();
    if (eraseKey(*e)) {
        if (!e->isAutoRepeat()) holdErase(true);
        return e->accept();
    }
    if (compare_ && drag_ == Drag::None && !(e->modifiers() & ~Qt::KeypadModifier)) {
        if (e->key() == Qt::Key_Escape || e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) return emit compareEndRequested();
    }
    if (compareKey(*e)) return e->accept();
    if ((drag_ == Drag::Paint || (drag_ == Drag::Lasso && tools_->tool == Tool::Lasso)) && heldByStroke(*e)) return e->accept();
    if (drag_ == Drag::MoveLayer && tools_->tool == Tool::Move && e->key() == Qt::Key_Control) {
        pointerMove(lastPos_, 1.0, e->modifiers() | Qt::ControlModifier);
        return;
    }
    if (birdsEye_ && e->key() == Qt::Key_Escape) { // la vue d'ensemble reste
        endBirdsEye(false);
        return;
    }
    selectionBrushModifier(e->key(), true);
    if (e->key() == Qt::Key_Control && shapeAway_) { // la Sélection directe prêtée remontre le tracé caché par Échap
        mods_.setFlag(Qt::ControlModifier, true);
        update();
    }
    if (magnetic_ && e->key() == Qt::Key_Alt && !e->isAutoRepeat()) {
        mods_.setFlag(Qt::AltModifier, true);
        magnetic_->altChanged(true);
        update();
    }
    if ((tools_->tool == Tool::Count || isPuppetWarping()) && e->key() == Qt::Key_Alt) mods_.setFlag(Qt::AltModifier, true);
    if (tools_->tool == Tool::SelectionBrush && !isTransforming() && !(e->modifiers() & ~Qt::KeypadModifier)) {
        if (drag_ == Drag::SelectBrush && e->key() == Qt::Key_Escape) {
            pointerRelease(); // Le trait est conservé jusqu'à la touche. La suite du glisser est ignorée.
            return;
        }
        if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
            if (drag_ == Drag::None) emit toolOpacityRequested();
            return;
        }
    }
    if (e->key() == Qt::Key_Alt && !e->isAutoRepeat() && tools_->tool == Tool::Eraser && tools_->eraserMode == EraserMode::Block && session_->historyHasActiveLayer())
        ++tools_->lineBreaks; // Alt inverse « Effacer de l'historique » : la prochaine marque part seule (PhotoCraft #28494)
    if (tools_->tool == Tool::AdjustmentBrush && tools_->adjustmentBrush.chooseObject && (e->key() == Qt::Key_Alt || e->key() == Qt::Key_Control)) {
        mods_.setFlag(e->key() == Qt::Key_Alt ? Qt::AltModifier : Qt::ControlModifier, true);
        syncObjectFinder();
    }
    if (e->key() == Qt::Key_Shift) holdShift(true);
    if (e->key() == Qt::Key_Alt) holdAlt(true);
    if (e->key() == Qt::Key_Shift && (tools_->tool == Tool::PaintBucket || tools_->tool == Tool::Type) && drag_ == Drag::None) updateCursorShape();
    if (e->key() == Qt::Key_Shift || e->key() == Qt::Key_Alt || e->key() == Qt::Key_Control)
        showShiftAdds((e->key() == Qt::Key_Shift || (e->modifiers() & Qt::ShiftModifier)) && e->key() != Qt::Key_Alt && e->key() != Qt::Key_Control &&
                      !(e->modifiers() & (Qt::AltModifier | Qt::ControlModifier)));
    if ((e->key() == Qt::Key_Shift || e->key() == Qt::Key_Alt) && marksSelection() && drag_ == Drag::None) { // Maj, Alt : plus de contour à déplacer
        mods_.setFlag(e->key() == Qt::Key_Shift ? Qt::ShiftModifier : Qt::AltModifier, true);
        updateCursorShape();
    }
    if ((drag_ == Drag::BrushResize || drag_ == Drag::ColorHud) && e->key() == Qt::Key_Escape) { // les valeurs atteintes restent
        gestureRelease();
        return;
    }
    if (e->key() == Qt::Key_Control) { // Sélection auto s'inverse : le survol aussi
        mods_.setFlag(Qt::ControlModifier, true);
        updateHoverOutline();
        if (otherPath(mods_)) update(); // un outil de forme le montre tant qu'il prête la Sélection de tracé
    }
    if ((e->key() == Qt::Key_Control || e->key() == Qt::Key_Alt) && drag_ == Drag::None)
        updateCursorShape(); // loupe + ou − selon les touches tenues
    if (e->key() == Qt::Key_Control && ToolState::typeTool(tools_->tool) && drag_ == Drag::None) updateCursorShape(); // Déplacement momentané
    if (text_ && textKey(e)) return;
    if (sliceKey(e)) return;
    if (tools_->tool == Tool::Artboard && !isTransforming() && artboardKey(e, arrowDelta(e))) return;
    if (frameTransform_ && e->key() == Qt::Key_Escape) {
        cancelTransform();
        return;
    }
    if (tools_->tool == Tool::Frame && !isTransforming() && frameKey(e, arrowDelta(e))) return;
    if (isPuppetWarping() && drag_ == Drag::Puppet) {
        if (e->key() == Qt::Key_Escape) puppetCancelDrag();
        else if (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) {
            pointerRelease();
            puppetRemoveSelected();
        }
        return;
    }
    if (isPerspectiveWarping() && drag_ == Drag::PerspectiveWarp) {
        if (e->key() == Qt::Key_Escape) perspectiveCancelDrag();
        return;
    }
    // Le trait s'arrête au pointeur et reste : Forme d'historique artistique, et à la souris le Pinceau et la Gomme sans accumulation
    // et le Crayon, la Goutte d'eau, le Tampon de duplication et le Remplacement de couleur, qui n'a pas d'aérographe (PhotoCraft
    // #31976, #17608, #33021, #33097, #33408, #33270, #33310) ; de même la Forme d'historique, la Gomme d'arrière-plan et le
    // Correcteur (#33987, #33096, #33996)
    const auto keeps = [this] {
        if (retouch_ && (tools_->tool == Tool::ColorReplacement || tools_->tool == Tool::BackgroundEraser)) return true;
        if (retouch_ && tools_->tool == Tool::Dodge) return !(pressMods_ & Qt::AltModifier) && !retouch_->settings().buildUp; // PhotoCraft #33505
        if (retouch_) return tools_->tool == Tool::Blur && !(pressMods_ & Qt::AltModifier); // Alt en fait la Netteté, non mesurée
        if (heal_) return tools_->tool == Tool::Healing;
        if (!stroke_) return false;
        if (tools_->tool == Tool::CloneStamp) return true; // l'aérographe n'y fait rien
        const bool airless = !stroke_->settings().buildUp;
        if (tools_->tool == Tool::Eraser) return !strokeFromHistory_ && (airless || tools_->eraserMode != EraserMode::Brush); // Crayon et Pavé n'ont pas d'aérographe
        return !strokeErases_ && (tools_->tool == Tool::Pencil || ((tools_->tool == Tool::Brush || tools_->tool == Tool::HistoryBrush) && airless));
    };
    if (e->key() == Qt::Key_Escape && drag_ == Drag::Paint && (art_ || (!penDown_ && keeps()))) {
        pointerRelease();
        return;
    }
    if (e->key() == Qt::Key_Escape && drag_ == Drag::Paint) return cancelStroke();
    if (e->key() == Qt::Key_Escape && drag_ == Drag::ShapeBox) {
        shapeBoxCancel();
        return;
    }
    if (e->key() == Qt::Key_Escape && pathLent_) {
        lentPathCancel();
        return;
    }
    if (e->key() == Qt::Key_Escape && drag_ == Drag::TextPath) {
        textPathCancel();
        return;
    }
    if (textPathNudge(e, true)) return;
    if (e->key() == Qt::Key_Escape && drag_ == Drag::Quick) { // le trait est abandonné (PhotoCraft)
        path_.clear();
        drag_ = Drag::None;
        updateCursorShape();
        update();
        return;
    }
    if (e->key() == Qt::Key_Escape && drag_ == Drag::Sampler) { // aucun point nouveau, ou le point à sa place (PhotoCraft #11729)
        std::vector<QPoint> points = session_->samplers();
        if (samplerDrag_ >= 0 && samplerDrag_ < static_cast<int>(points.size())) {
            if (samplerNew_) points.erase(points.begin() + samplerDrag_);
            else points[static_cast<size_t>(samplerDrag_)] = samplerAnchor_;
            session_->setSamplers(std::move(points), false);
        }
        samplerDrag_ = -1;
        drag_ = Drag::None;
        updateCursorShape();
        update();
        return;
    }
    if (e->key() == Qt::Key_Escape && drag_ == Drag::RulerZero) {
        drag_ = Drag::None;
        updateCursorShape();
        update();
        return;
    }
    if (e->key() == Qt::Key_Escape && drag_ == Drag::Count) { // ni repère posé ni repère déplacé (PhotoCraft #33322)
        drag_ = Drag::None;
        countDrag_ = {-1, -1};
        updateCursorShape();
        return;
    }
    if (tools_->tool == Tool::Ruler && rulerKey(e)) return;
    if (e->key() == Qt::Key_Escape && drag_ == Drag::Bucket) { // rien n'est rempli
        drag_ = Drag::None;
        updateCursorShape();
        return;
    }
    if (e->key() == Qt::Key_Escape && drag_ == Drag::Patch) {
        endPatchDrag();
        return;
    }
    if (e->key() == Qt::Key_Escape && drag_ == Drag::Gradient) { // #17522
        gradientDrawCancel(true);
        emit hoverChanged(toDoc(unrotate(hoverAt_)));
        emit gradientGestureChanged();
        return;
    }
    if (e->key() == Qt::Key_Escape && outlineGesture_) {
        drag_ = Drag::None;
        outlineGesture_.reset();
        cancelPolygon();
        return;
    }
    if (e->key() == Qt::Key_Escape && drag_ == Drag::LiveGradient) { // la retouche en cours s'efface
        if (liveDrag_.layer >= 0 && liveDrag_.layer < session_->doc().layerCount()) session_->setLayerFill(liveDrag_.layer, liveDrag_.base);
        drag_ = Drag::None;
        liveDrag_ = {};
        update();
        emit gradientGestureChanged();
        return;
    }
    if (gradientPickerKey(e)) {
        if (!e->isAutoRepeat()) {
            const QPoint at = lastPos_.isNull() ? viewRect().center() : viewRotation().map(lastPos_).toPoint();
            emit gradientPickerRequested(mapToGlobal(at));
        }
        return;
    }
    if (tools_->tool == Tool::Gradient && liveKey(e)) return;
    // Outil Annotation : Suppr ou Retour arrière supprime la note choisie (après une question), jamais le calque
    if (tools_->tool == Tool::Note && (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) && session_->selectedNote() >= 0) {
        emit deleteNoteRequested(session_->selectedNote());
        return;
    }
    if (!freeform_.empty()) {
        switch (e->key()) {
        case Qt::Key_Escape: cancelFreeform(); return;
        case Qt::Key_Backspace:
        case Qt::Key_Delete: retractFreeform(); return;
        case Qt::Key_Return:
        case Qt::Key_Enter: finishFreeform(); return;
        default: break;
        }
    }
    if (ToolState::pathTool(tools_->tool) && drag_ == Drag::None && !polygon_) {
        // Ctrl + Entrée : le tracé choisi devient la sélection ; avec Maj il s'y ajoute, avec Alt il s'en retire, avec les
        // deux il la croise (PhotoCraft #8015, #7726)
        // qui, comme dans Photoshop, n'est alors plus choisi ni montré ; l'état a le nom de celui de la boîte (#22326)
        if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && (e->modifiers() & Qt::ControlModifier) && session_->pathAt(session_->targetPath())) {
            endPath();
            const int target = session_->targetPath();
            const bool shift = e->modifiers() & Qt::ShiftModifier, alt = e->modifiers() & Qt::AltModifier;
            const img::Mask::Op op = shift && alt ? img::Mask::Op::Intersect : shift ? img::Mask::Op::Add : alt ? img::Mask::Op::Subtract : img::Mask::Op::Replace;
            if (session_->selectionFromPath(target, 0, true, op, {}, Session::tr("Modification de la sélection")) && target != Session::kLayerPath) {
                pathSel_.clear();
                session_->forgetPath();
                emit pathSelectionChanged();
            }
            return;
        }
        if ((tools_->tool == Tool::PathSelection || tools_->tool == Tool::DirectSelection) && !isTransforming() && !text_ && !camBox_ &&
            componentArrow(e) && nudgeComponents(arrowDelta(e))) return;
        if (pathEndKey(e)) return;
        if (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) {
            if (deleteSelectedPathParts()) return;
            if (deletableTargetPath()) {
                const int target = session_->toolPath();
                session_->deletePath(target, tr("Supprimer le tracé"));
                update();
                return;
            }
        }
    }
    if (camBox_ && drag_ == Drag::None) {
        if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
            commitContentMoveBox();
            return;
        }
        if (e->key() == Qt::Key_Escape) {
            cancelContentMoveBox();
            return;
        }
    }
    if (removeLive() && drag_ == Drag::None) {
        if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && commitRemove()) return;
        if (e->key() == Qt::Key_Escape && cancelRemove()) return;
    }
    if (e->key() == Qt::Key_Escape && tools_->tool == Tool::RotateView && !isTransforming() && drag_ == Drag::None) {
        setViewAngle(0); // Échap : retour à l'affichage droit, comme dans Photoshop
        return;
    }
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
        holdSpace(this);
        return;
    }
    if (isPerspectiveWarping() && drag_ == Drag::None) {
        switch (e->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (!holdEnter) commitTransform();
            return;
        case Qt::Key_Escape: cancelTransform(); return;
        case Qt::Key_Delete:
        case Qt::Key_Backspace: perspectiveRemoveSelected(); return;
        case Qt::Key_PageDown: perspectiveNextCorner(1); return;
        case Qt::Key_PageUp: perspectiveNextCorner(-1); return;
        default:
            if (componentArrow(e)) perspectiveNudge(arrowDelta(e));
            return;
        }
    }
    if (isPuppetWarping() && drag_ == Drag::None) {
        puppetKey(e, componentArrow(e) ? arrowDelta(e) : QPoint());
        return;
    }
    if (isTransforming() && drag_ == Drag::None) {
        const double step = (e->modifiers() & Qt::ShiftModifier) ? 10 : 1;
        QPointF d;
        switch (e->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (!holdEnter) applyTransform();
            return;
        case Qt::Key_Escape:
            // Un fractionnement armé sur la grille se désarme seul : la déformation et ses modifications restent, et
            // l'Échap suivant annule. Un cylindre n'a pas de grille à fractionner (PhotoCraft #27832).
            if (TransformState& t = tools_->transform; t.warp && t.warp->style != img::WarpStyle::Cylinder && t.pendingSplit) {
                t.pendingSplit.reset();
                updateCursorShape();
                update();
                emit transformChanged();
                return;
            }
            cancelTransform();
            return;
        case Qt::Key_Left: d = {-step, 0}; break;
        case Qt::Key_Right: d = {step, 0}; break;
        case Qt::Key_Up: d = {0, -step}; break;
        case Qt::Key_Down: d = {0, step}; break;
        default: break;
        }
        if (!d.isNull() && tools_->transform.warp) { // Déformation : les ancres choisies, sinon tout se déplace ;
            // un style et un cylindre restent ce qu'ils sont, dans le sens de l'écran, un pas annulable (PhotoCraft #27831)
            d = nudgeInView(d.toPoint());
            img::Warp& w = *tools_->transform.warp;
            if (const std::vector<size_t> sel = warpSelection(); !sel.empty()) {
                const std::vector<img::P2> base = w.mesh->points;
                w.mesh->dragPoints(base, sel, sel.front(), {d.x(), d.y()});
            } else {
                tools_->transform.nudgeWarp(d.x(), d.y());
            }
            update();
            emit transformChanged();
            return;
        }
        if (!d.isNull()) { // flèches : la boîte se déplace d'un pixel, dix avec Maj
            tools_->transform.movePivotTo(tools_->transform.pivot() + d);
            stepNudge_ = true;
            update();
            emit transformChanged();
            return;
        }
    }
    // Pendant un glissement de la grille, une flèche est perdue : elle n'atteint pas le calque derrière
    if (isTransforming() && tools_->transform.warp && drag_ == Drag::Transform && !arrowDelta(e).isNull()) return;
    if (drag_ == Drag::LayerMarquee && e->key() == Qt::Key_Escape) {
        endLayerMarquee();
        return;
    }
    if (e->key() == Qt::Key_Escape && (cancelMoveGesture() || cancelFrameGesture() || cancelHandleGesture())) return;
    if ((tools_->tool == Tool::Crop || tools_->tool == Tool::PerspectiveCrop) && drag_ == Drag::None) {
        if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
            commitCrop();
            return;
        }
        if (e->key() == Qt::Key_Escape) {
            // Le cadre de départ, sans recadrage en attente ni ligne de redressement, ne retient pas le plein écran (PhotoCraft #7315)
            if (tools_->tool == Tool::Crop && screenMode_ == 2 && !cropPending() && !tools_->crop.straighten) emit standardScreenRequested();
            else cancelCrop();
            return;
        }
        if (cropKey(e)) return;
    }
    if (draft_.isOpen()) {
        const Qt::KeyboardModifiers added = e->key() == Qt::Key_Alt ? Qt::AltModifier : e->key() == Qt::Key_Shift ? Qt::ShiftModifier : Qt::NoModifier;
        if (added != Qt::NoModifier) {
            mods_ = e->modifiers() | added;
            draftKeys(mods_);
            if (draft_.betweenClicks() && draft_.band()) draftStep(draft_.hover({toDoc(lastPos_).x(), toDoc(lastPos_).y()}, draftKeysOf(mods_)));
            updateCursorShape();
            return;
        }
        // Le bouton tenu : Échap abandonne, Retour arrière et Suppr sont ignorés (PhotoCraft #18127)
        if (draft_.isDown()) {
            if (e->key() == Qt::Key_Escape) return cancelPolygon();
            if (e->key() == Qt::Key_Backspace || e->key() == Qt::Key_Delete) return;
        }
    }
    if (polygon_) {
        switch (e->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (polygonTool_ == Tool::FreeformPen) finishMagneticPen(false, false);
            else closePolygon(e->modifiers() & Qt::AltModifier);
            return;
        case Qt::Key_Escape: cancelPolygon(); return;
        case Qt::Key_Backspace:
        case Qt::Key_Delete:
            if (magnetic_) {
                if (!magnetic_->retract(magneticSettings())) cancelPolygon();
            } else {
                draftStep(draft_.retractClicked());
            }
            update();
            return;
        default: break;
        }
    }
    if ((drag_ == Drag::Marquee || drag_ == Drag::MoveOutline || drag_ == Drag::MoveLayer || drag_ == Drag::MoveSelected || drag_ == Drag::Gradient || drag_ == Drag::Artboard || (drag_ == Drag::Patch && e->key() == Qt::Key_Shift)) && (e->key() == Qt::Key_Shift || e->key() == Qt::Key_Alt)) {
        // La contrainte change sans attendre le prochain mouvement de la souris
        pointerMove(lastPos_, 1.0, e->modifiers() | (e->key() == Qt::Key_Shift ? Qt::ShiftModifier : Qt::AltModifier));
        return;
    }
    const QPoint d = arrowDelta(e);
    // Déplacement basé sur le contenu aussi, sauf quand sa boîte est posée : bouger la sélection derrière elle l'abandonnerait (#33336)
    const bool nudgesOutline = outlineTool() || (tools_->tool == Tool::ContentAwareMove && !camBox_);
    if (!d.isNull() && nudgesOutline && !(e->modifiers() & Qt::ControlModifier) && session_->doc().hasSelection() && drag_ == Drag::None && !polygon_) {
        session_->nudge(QStringLiteral("selection"), nudgePause(), [&] {
            session_->moveOutlineTo(session_->doc().selection(), d.x(), d.y());
            session_->endMoveOutline();
        });
        recordNudge(d, recorder::Op::Outline);
        return;
    }
    const bool momentary = (e->modifiers() & Qt::ControlModifier) && ctrlNudges();
    if (!d.isNull() && (tools_->tool == Tool::Move || momentary)) {
        // Ctrl cède les flèches à l'outil Déplacement, et Alt en plus duplique d'abord le calque (PhotoCraft #2474, #28294).
        const bool copy = e->modifiers() & Qt::AltModifier, pixels = session_->doc().hasSelection() || session_->hasFloatingPixels();
        bool copied = false;
        if (copy && !pixels && session_->doc().activeLayer() && !session_->doc().activeLayer()->positionLocked())
            if ((copied = session_->duplicateForMove())) recorder::add({.kind = recorder::Kind::DuplicateLayer});
        // Sans Maj, un pixel d'écran : plusieurs pixels entiers du document en vue réduite (PhotoCraft #9511)
        const int step = e->modifiers() & Qt::ShiftModifier ? 1 : std::max(1, static_cast<int>(std::floor(1 / zoom_ * (1 + 1e-7))));
        nudgeLayer(d.x() * step, d.y() * step, copy && pixels, copied);
        return;
    }
    if ((e->key() == Qt::Key_Left || e->key() == Qt::Key_Right) && tools_->painting() && tools_->arrowsRotateTip && drag_ == Drag::None &&
        !(e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
        // ← et → : la pointe tourne d'un degré, de 15 avec Maj ; → dans le sens des aiguilles d'une montre (PhotoCraft)
        float& angle = tools_->activeBrush().angle;
        angle = std::remainder(angle + (e->key() == Qt::Key_Left ? 1.0f : -1.0f) * ((e->modifiers() & Qt::ShiftModifier) ? 15.0f : 1.0f), 360.0f);
        if (angle <= -180) angle += 360;
        emit brushResized();
        update();
        return;
    }
    if (e->key() == Qt::Key_Escape && e->modifiers() == Qt::NoModifier && drag_ == Drag::None && !isTransforming() && idleEscape()) return;
    if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && tools_->tool == Tool::Move && drag_ == Drag::None && session_->hasFloatingPixels()) {
        session_->dropFloating(); // Entrée pose les pixels déplacés (PhotoCraft)
        return;
    }
    if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && !(e->modifiers() & ~Qt::KeypadModifier) && tools_->tool == Tool::Brush &&
        !isTransforming() && !isEditingText()) {
        if (drag_ == Drag::None) emit toolOpacityRequested(); // rien pendant un trait (PhotoCraft #17611)
        return;
    }
    if (digitKey(e) || blendKey(e) || pageKey(e)) return;
    if ((e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) && !(e->modifiers() & ~Qt::KeypadModifier) && !e->isAutoRepeat() && drag_ == Drag::None &&
        !isTransforming() && !isEditingText() && (e->key() == Qt::Key_Backspace || !session_->doc().hasSelection())) {
        emit deletePressed();
        return;
    }
    QWidget::keyPressEvent(e);
}

void CanvasWidget::keyReleaseEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Alt && !e->isAutoRepeat()) endGlide(); // un zoom arrière à l'Alt + clic s'achève aussitôt (PhotoCraft #18683)
    if (eraseHeld_ && (e->key() == Qt::Key_QuoteLeft || e->key() == Qt::Key_AsciiTilde || e->key() == Qt::Key_twosuperior)) {
        if (!e->isAutoRepeat()) holdErase(false);
        return e->accept();
    }
    if (drag_ == Drag::MoveLayer && tools_->tool == Tool::Move && e->key() == Qt::Key_Control) {
        pointerMove(lastPos_, 1.0, e->modifiers() & ~Qt::ControlModifier);
        return;
    }
    if ((e->key() == Qt::Key_Shift || e->key() == Qt::Key_Alt) && !e->isAutoRepeat() && marksSelection() && drag_ == Drag::None) {
        mods_.setFlag(e->key() == Qt::Key_Shift ? Qt::ShiftModifier : Qt::AltModifier, false);
        updateCursorShape();
    }
    selectionBrushModifier(e->key(), false);
    if (e->key() == Qt::Key_Alt && !e->isAutoRepeat() && drag_ == Drag::None && !freeform_.empty()) {
        finishFreeform();
        return;
    }
    if (magnetic_ && e->key() == Qt::Key_Alt && !e->isAutoRepeat()) {
        mods_.setFlag(Qt::AltModifier, false);
        magnetic_->altChanged(false);
        update();
    }
    if ((tools_->tool == Tool::Count || isPuppetWarping()) && e->key() == Qt::Key_Alt) mods_.setFlag(Qt::AltModifier, false);
    if (tools_->tool == Tool::AdjustmentBrush && tools_->adjustmentBrush.chooseObject && (e->key() == Qt::Key_Alt || e->key() == Qt::Key_Control)) {
        mods_.setFlag(e->key() == Qt::Key_Alt ? Qt::AltModifier : Qt::ControlModifier, false);
        syncObjectFinder();
    }
    if (e->key() == Qt::Key_Shift) holdShift(false);
    if (e->key() == Qt::Key_Alt) holdAlt(false);
    if (e->key() == Qt::Key_Shift && (tools_->tool == Tool::PaintBucket || tools_->tool == Tool::Type) && drag_ == Drag::None) updateCursorShape();
    if (e->key() == Qt::Key_Shift) showShiftAdds(false);
    if (drag_ == Drag::BrushResize && (e->key() == Qt::Key_Alt || (resizeCtrl_ && e->key() == Qt::Key_Control))) {
        gestureRelease();
        return;
    }
    if (drag_ == Drag::ColorHud && e->key() == Qt::Key_Space && !e->isAutoRepeat()) { // dégelé : la couleur sous le pointeur
        holdSpace(nullptr);
        pickHud(hudPos_);
        return;
    }
    if (e->key() == Qt::Key_Control) { // Sélection auto s'inverse : le survol aussi
        mods_.setFlag(Qt::ControlModifier, false);
        if (tools_->tool == Tool::Move && extras_.smartGuides) update(); // effacer les distances
        if (ToolState::shapeTool(tools_->tool) || shapeAway_) update();
        updateHoverOutline();
    }
    if ((e->key() == Qt::Key_Control || e->key() == Qt::Key_Alt) && drag_ == Drag::None)
        updateCursorShape();
    if (e->key() == Qt::Key_Control && ToolState::typeTool(tools_->tool) && drag_ == Drag::None) {
        updateCursorShape();
        update(); // le cadre du texte en cours
    }
    if (draft_.isOpen() && (e->key() == Qt::Key_Alt || e->key() == Qt::Key_Shift)) {
        mods_ = e->modifiers() & ~(e->key() == Qt::Key_Alt ? Qt::AltModifier : Qt::ShiftModifier);
        draftKeys(mods_); // Lasso en segments droits : Alt relâché ferme la sélection
        if (draft_.betweenClicks()) draftStep(draft_.hover({toDoc(lastPos_).x(), toDoc(lastPos_).y()}, draftKeysOf(mods_)));
        updateCursorShape();
        return;
    }
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
        holdSpace(nullptr);
        return;
    }
    if ((drag_ == Drag::Marquee || drag_ == Drag::MoveOutline || drag_ == Drag::MoveLayer || drag_ == Drag::MoveSelected || drag_ == Drag::Gradient || drag_ == Drag::Artboard || (drag_ == Drag::Patch && e->key() == Qt::Key_Shift)) && (e->key() == Qt::Key_Shift || e->key() == Qt::Key_Alt)) {
        pointerMove(lastPos_, 1.0, e->modifiers() & ~(e->key() == Qt::Key_Shift ? Qt::ShiftModifier : Qt::AltModifier));
        return;
    }
    QWidget::keyReleaseEvent(e);
}

// La vue qui tient la barre d'espace : une seule à la fois, celle dont l'appui déplace ou agrandit le document
void CanvasWidget::holdSpace(CanvasWidget* view)
{
    static QPointer<CanvasWidget> holder;
    if (holder == view) return;
    const QPointer<CanvasWidget> before = std::exchange(holder, view);
    for (CanvasWidget* c : {before.data(), view})
        if (c) {
            c->spaceDown_ = c == view;
            c->updateCursorShape();
            c->update();
        }
}

void CanvasWidget::enterEvent(QEnterEvent* e)
{
    hover_ = true;
    mods_ = e->modifiers();
    lastPos_ = unrotate(e->position());
    syncObjectFinder();
    setFocus(); // pour la barre d'espace
    update();
}

// Maj seule, sur l'image, avec un outil Rectangle, Ellipse ou ligne de sélection : la barre montre Ajouter jusqu'à ce qu'on la
// lâche, sans changer le mode choisi (PhotoCraft #18124)
void CanvasWidget::showShiftAdds(bool on)
{
    const Tool t = tools_->tool;
    on = on && hover_ && !isTransforming() && (t == Tool::RectMarquee || t == Tool::EllipseMarquee || t == Tool::SingleRowMarquee || t == Tool::SingleColumnMarquee);
    if (std::exchange(shiftAdds_, on) != on) emit shiftAddsChanged(on);
}

void CanvasWidget::leaveEvent(QEvent*)
{
    showShiftAdds(false);
    hover_ = false;
    syncBrushPreview(false);
    syncObjectFinder();
    updateHoverOutline();
    hoverTimer_.stop();
    emit hoverChanged(std::nullopt);
    update();
}

void CanvasWidget::paintRuler(QPainter& p)
{
    const QPointF a = fromDoc(ruler_->start), b = fromDoc(ruler_->end);
    drawRulerLine(p, a, b, ruler_->protractor ? std::optional(fromDoc(*ruler_->protractor)) : std::nullopt);
}

// Ce qu'un appui prend de la règle : un carré de 8 pixels d'écran de chaque côté d'un point, puis la même distance à la ligne ; les
// branches d'un rapporteur ne prennent rien (PhotoCraft #11981)
std::optional<CanvasWidget::RulerPart> CanvasWidget::rulerPartAt(QPointF pos) const
{
    if (!ruler_ || !extras_.samplers) return {};
    const auto near = [&](QPointF doc) {
        const QPointF d = fromDoc(doc) - pos;
        return std::abs(d.x()) <= 8 && std::abs(d.y()) <= 8;
    };
    if (ruler_->protractor && near(*ruler_->protractor)) return RulerPart::Protractor;
    if (near(ruler_->end)) return RulerPart::End;
    if (near(ruler_->start)) return ruler_->protractor ? RulerPart::Whole : RulerPart::Start;
    if (ruler_->protractor) return {};
    const QPointF a = fromDoc(ruler_->start), ab = fromDoc(ruler_->end) - a, ap = pos - a;
    const double len = QPointF::dotProduct(ab, ab), t = len > 0 ? QPointF::dotProduct(ap, ab) / len : -1;
    if (t < 0 || t > 1 || std::hypot(ap.x() - t * ab.x(), ap.y() - t * ab.y()) > 8) return {};
    return RulerPart::Whole;
}

// Échap pendant le glisser rend la règle d'avant (PhotoCraft #11986) ; les flèches la déplacent d'un pixel, de dix avec Maj, et
// Suppr l'efface
bool CanvasWidget::rulerKey(QKeyEvent* e)
{
    if (!ruler_ || isTransforming() || isEditingText()) return false;
    if (drag_ == Drag::Ruler && e->key() == Qt::Key_Escape) {
        drag_ = Drag::None;
        ruler_ = rulerBefore_;
        updateCursorShape();
        update();
        emit rulerChanged();
        return true;
    }
    if (drag_ != Drag::None || (e->modifiers() & ~(Qt::ShiftModifier | Qt::KeypadModifier))) return false;
    if (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) {
        clearRuler();
        return true;
    }
    const QPoint arrow = arrowDelta(e);
    if (arrow.isNull()) return false;
    const QPointF by = nudgeInView(arrow);
    ruler_->start += by;
    ruler_->end += by;
    if (ruler_->protractor) *ruler_->protractor += by;
    update();
    emit rulerChanged();
    return true;
}

void CanvasWidget::readRuler()
{
    std::optional<Ruler> now;
    if (const auto& r = session_->doc().ruler)
        now = Ruler{QPointF(r->x1, r->y1), QPointF(r->x2, r->y2), r->protractor ? std::optional<QPointF>(QPointF(r->px, r->py)) : std::nullopt};
    const auto same = [](const Ruler& a, const Ruler& b) { return a.start == b.start && a.end == b.end && a.protractor == b.protractor; };
    if (now.has_value() == ruler_.has_value() && (!now || same(*now, *ruler_))) return;
    ruler_ = now;
    update();
    emit rulerChanged();
}

void CanvasWidget::storeRuler()
{
    std::optional<img::Document::RulerLine> r;
    if (ruler_) {
        r = img::Document::RulerLine{ruler_->start.x(), ruler_->start.y(), ruler_->end.x(), ruler_->end.y(), ruler_->protractor.has_value(),
                                     ruler_->protractor ? ruler_->protractor->x() : 0, ruler_->protractor ? ruler_->protractor->y() : 0};
    }
    session_->setRuler(r);
}

void CanvasWidget::clearRuler()
{
    if (!ruler_) return;
    ruler_.reset();
    update();
    emit rulerChanged();
}

bool CanvasWidget::straightenLayer(bool keepSize)
{
    if (!ruler_) return false;
    const img::Layer* layer = session_->doc().activeLayer();
    if (layer && !session_->doc().shown(session_->doc().active())) {
        emit message(tr("Impossible de redresser le calque : le calque cible est masqué."));
        return false;
    }
    // Recadrage par défaut pour l'arrière-plan (règle de PhotoCraft) ; Alt : sans recadrer
    const bool crop = !keepSize && (!layer || layer->background);
    if (!session_->straighten(ruler_->start, ruler_->end, crop, tools_->transformInterpolation())) return false;
    ruler_.reset(); // comme dans Photoshop, la ligne disparaît après le redressement
    update();
    emit rulerChanged();
    return true;
}

// ---- Outils de tracé ----

img::Path* CanvasWidget::currentPath() const
{
    return session_->pathAt(session_->editedPath());
}

// Le tracé que l'appui modifie : le tracé choisi, ou le tracé de travail montré sans l'être, et qui ne le devient pas (de même la
// forme du calque actif derrière un tracé du document choisi, sauf pour la Sélection de tracé). La
// Sélection de tracé ne le vise que si rien d'autre ne l'est ; la Sélection directe et les outils de point, dès que leur appui
// manque le tracé choisi ; la Plume, pour en changer les points (PhotoCraft target_path, direct_select::candidates). Un bout
// repris par la Plume ne le choisit qu'à la fin du dessin. Un appui dans le vide garde le tracé modifié.
void CanvasWidget::aimPath(QPointF pos, Tool tool, bool direct, Qt::KeyboardModifiers mods)
{
    if (penSub_ >= 0 || !showTargetPath_) return;
    const int active = session_->editsTypePath() ? Session::kLayerPath : session_->activePath(), target = session_->toolPath();
    const bool aimed = session_->editedPath() != active, away = !direct && shapePutAway(), only = tool == Tool::PathSelection && !direct;
    const int work = !only ? session_->shownWorkPath(direct) : target == active ? -1 : target;
    const img::Path *p = session_->pathAt(work), *own = away ? nullptr : session_->pathAt(active);
    const auto back = [&] {
        if (!aimed) return;
        pathSel_.clear();
        session_->editPath(active);
    };
    if (only) {
        if (!p) return back();
        if (componentAt(*p, false, pos).part < 0) return;
        if (!aimed) pathSel_.clear();
        session_->editPath(work);
        return;
    }
    if (aimed)
        if (const int part = pathHit(pos, true).part; part == 1 || part == 2) return; // une tangente de ses points choisis
    if (own && (aimed ? pathHit(*own, pos, false) : pathHit(pos, true)).part >= 0) return back();
    // Conversion de point : chaque calque de forme choisi, celui du dessus d'abord (PhotoCraft #33381)
    for (const int index : convertedShapes()) {
        if (pathHit(session_->doc().layer(index).vmask->path, pos, false).part < 0) continue;
        pathSel_.clear();
        session_->setLayerSelection(session_->doc().selectedLayers(), index);
        return;
    }
    // Un tracé du document choisi : la forme du calque actif vient après lui, avant le tracé de travail
    const img::Layer* l = session_->doc().activeLayer();
    for (const int index : {active >= 0 && l && l->shape ? Session::kLayerPath : -1, work}) {
        p = session_->pathAt(index);
        if (!p) continue;
        const PathGrab g = pathHit(*p, pos, false);
        if (g.part < 0) continue;
        if (!direct && (tool == Tool::Pen || tool == Tool::FreeformPen)) {
            const img::Subpath& s = p->subpaths[static_cast<size_t>(g.sub)];
            const bool end = g.part == 0 && !s.closed && (g.knot == 0 || g.knot + 1 == static_cast<int>(s.knots.size()));
            if (tool != Tool::Pen || end || (!tools_->autoAddDelete && !(mods & Qt::AltModifier))) {
                // La Plume ne reprend un bout que du tracé choisi, ou de celui de travail si rien ne l'est ; la Plume libre, que
                // du tracé de travail choisi (PhotoCraft resume_target, work_path_ends)
                if (session_->chosenPath() != -1) return back();
                if (tool == Tool::Pen && end && !tools_->penShape) session_->editPath(index);
                return;
            }
        }
        if (session_->editedPath() != index) pathSel_.clear();
        session_->editPath(index);
        return;
    }
}

// Un segment cliqué s'y choisit seul, et Suppr y retire le segment ou le tracé visé
static bool picksSegments(Tool t)
{
    return t == Tool::DirectSelection || t == Tool::AddAnchorPoint || t == Tool::DeleteAnchorPoint || t == Tool::ConvertPoint;
}

std::vector<int> CanvasWidget::convertedShapes() const
{
    std::vector<int> shapes;
    const img::Document& doc = session_->doc();
    if (tools_->tool != Tool::ConvertPoint || penSub_ >= 0 || session_->chosenPath() != -1) return shapes;
    const std::vector<int> selected = doc.selectedLayers();
    for (auto it = selected.rbegin(); it != selected.rend(); ++it)
        if (const img::Layer& l = doc.layer(*it); *it != doc.activeOrNone() && l.shape && l.vmask && doc.shown(*it) && !l.pixelsLocked() && !l.positionLocked())
            shapes.push_back(*it);
    return shapes;
}

// La Sélection directe et les outils de point laissent telle quelle une forme verrouillée : ses pixels, ou sa position par
// elle-même (PhotoCraft #12730, #33485)
bool CanvasWidget::pathLocked() const
{
    const img::Layer* l = session_->editedPath() == Session::kLayerPath ? session_->doc().activeLayer() : nullptr;
    if (l && !l->vmask && l->text) return l->positionLocked() || l->pixelsLocked(); // le tracé d'un texte
    return l && l->shape && picksSegments(tools_->tool) && (l->pixelsLocked() || (l->locks == img::LockPosition && !l->groupLocks));
}

bool CanvasWidget::pathRefused()
{
    if (!pathLocked()) return false;
    QString name = toolName(tools_->tool);
    name[0] = name[0].toLower();
    emit message(tr("Impossible d'utiliser l'%1, car %2.").arg(name, tr("le calque est verrouillé")));
    return true;
}

// Rectangle de la Sélection directe : les points du premier tracé qui en a dedans, le tracé choisi, la forme active, puis
// celui de travail (PhotoCraft marquee_selection)
void CanvasWidget::aimMarquee(const QRectF& box)
{
    session_->editPath(pathMarqueeTarget_);
    pathSel_ = pathMarqueeBase_;
    const img::Layer* l = session_->doc().activeLayer();
    for (const int index : {session_->editsTypePath() ? Session::kLayerPath : session_->activePath(), session_->activePath() >= 0 && l && l->shape ? Session::kLayerPath : -1, session_->shownWorkPath(true)}) {
        const img::Path* p = session_->pathAt(index);
        std::set<std::pair<int, int>> inside;
        for (int si = 0; p && si < static_cast<int>(p->subpaths.size()); ++si) {
            const auto& knots = p->subpaths[static_cast<size_t>(si)].knots;
            for (int ki = 0; ki < static_cast<int>(knots.size()); ++ki)
                if (const img::PathPoint& a = knots[static_cast<size_t>(ki)].anchor; box.contains(QPointF(a.x, a.y))) inside.insert({si, ki});
        }
        if (inside.empty()) continue;
        if (index != pathMarqueeTarget_) pathSel_.clear();
        session_->editPath(index);
        pathSel_.merge(inside);
        return;
    }
}

// Partie du tracé choisi sous le pointeur : tangentes des points choisis (handles), ancrages, segments
CanvasWidget::PathGrab CanvasWidget::pathHit(QPointF pos, bool handles) const
{
    const img::Path* p = currentPath();
    return p ? pathHit(*p, pos, handles) : PathGrab{};
}

CanvasWidget::PathGrab CanvasWidget::pathHit(const img::Path& path, QPointF pos, bool handles) const
{
    const img::Path* p = &path;
    const auto near = [&](img::PathPoint q, double r) { return QLineF(fromDoc(QPointF(q.x, q.y)), pos).length() <= r; };
    if (handles)
        for (const auto& [si, ki] : pathSel_) {
            if (si < 0 || si >= static_cast<int>(p->subpaths.size()) || ki < 0 || ki >= static_cast<int>(p->subpaths[static_cast<size_t>(si)].knots.size())) continue;
            const img::Knot& k = p->subpaths[static_cast<size_t>(si)].knots[static_cast<size_t>(ki)];
            if (!(k.in == k.anchor) && near(k.in, 5)) return {si, ki, 1};
            if (!(k.out == k.anchor) && near(k.out, 5)) return {si, ki, 2};
        }
    for (int si = static_cast<int>(p->subpaths.size()) - 1; si >= 0; --si) {
        const auto& knots = p->subpaths[static_cast<size_t>(si)].knots;
        for (int ki = 0; ki < static_cast<int>(knots.size()); ++ki)
            if (near(knots[static_cast<size_t>(ki)].anchor, 5)) return {si, ki, 0};
    }
    const QPointF d = toDoc(pos);
    const double reach = tools_->tool == Tool::AddAnchorPoint ? 5.25 : 4; // cinq points de l'écran, pas six (PhotoCraft #12732)
    for (int si = static_cast<int>(p->subpaths.size()) - 1; si >= 0; --si)
        if (const auto hit = img::hitSegment(p->subpaths[static_cast<size_t>(si)], {d.x(), d.y()}, reach / zoom_))
            return {si, static_cast<int>(hit->first), 4, hit->second};
    return {};
}

void CanvasWidget::endPath()
{
    if (penSub_ < 0 && freeform_.empty()) return;
    if (penSub_ >= 0) penLeftSel_ = true;
    penEnd();
    update();
}

void CanvasWidget::penStart(int sub, size_t kept)
{
    const img::History& h = session_->history();
    penBase_ = h.index() >= 0 ? h.stateId(h.index()) : 0;
    penBack_ = 0;
    penSub_ = sub;
    penKept_ = kept;
}

void CanvasWidget::penEnd(bool chosen)
{
    if (penEnds_.size() > 200) penEnds_.erase(penEnds_.begin(), penEnds_.begin() + 100);
    if (const img::Path* p = currentPath(); penSub_ >= 0 && chosen && p && penSub_ < static_cast<int>(p->subpaths.size())) {
        const img::History& h = session_->history();
        penEnds_.push_back({tools_->tool, session_->editedPath(), penSub_, penKept_, penBase_, h.index() >= 0 ? h.stateId(h.index()) : 0,
                            p->subpaths[static_cast<size_t>(penSub_)].closed});
    }
    const bool drew = std::exchange(penSub_, -1) >= 0;
    if (drew && chosen && currentPath()) session_->setActivePath(session_->editedPath());
    if (drew) emit penDraftChanged();
}

// Annuler jusque dans un tracé fini le rend à l'outil qui l'a dessiné ; les annulations suivantes en ôtent les points un à un, et
// Rétablir le finit de nouveau (PhotoCraft #6619)
void CanvasWidget::penAgain()
{
    const img::History& h = session_->history();
    if (drag_ != Drag::None || h.index() < 0 || (tools_->tool != Tool::Pen && tools_->tool != Tool::CurvaturePen)) return;
    const uint64_t now = h.stateId(h.index());
    if (penSub_ >= 0) {
        if (penBack_ && now == penBack_) {
            penBack_ = 0;
            penEnd();
        }
        return;
    }
    for (auto it = penEnds_.rbegin(); it != penEnds_.rend(); ++it) {
        const PenEnd e = *it;
        if (e.tool != tools_->tool || now <= e.base || (e.closed ? now > e.last : now >= e.last)) continue;
        const img::Path* p = session_->pathAt(e.target);
        if (!p || e.sub >= static_cast<int>(p->subpaths.size())) return;
        const img::Subpath& s = p->subpaths[static_cast<size_t>(e.sub)];
        if (s.closed || s.knots.empty()) return;
        if (session_->editedPath() != e.target) session_->editPath(e.target, true);
        penSub_ = e.sub;
        penKept_ = e.kept;
        penBase_ = e.base;
        penBack_ = e.closed ? 0 : e.last;
        pathSel_ = {{e.sub, static_cast<int>(s.knots.size()) - 1}};
        emit pathSelectionChanged();
        update();
        return;
    }
}

// Entrée de l'outil Suppression de point : oublie le tracé enregistré visé, sans état d'historique. Le panneau Tracés, dont la
// liste garde le clavier après un clic, l'appelle aussi (PhotoCraft #33466)
bool CanvasWidget::putPathAway()
{
    const int active = session_->activePath();
    if (tools_->tool != Tool::DeleteAnchorPoint || drag_ != Drag::None || isTransforming() || penSub_ >= 0 || active < 0 ||
        session_->paths()[static_cast<size_t>(active)].work) return false;
    pathSel_.clear();
    anchorsHidden_ = -1;
    session_->forgetPath();
    emit pathSelectionChanged();
    update();
    return true;
}

// Entrée et Échap des outils de tracé (PhotoCraft). Échap finit le sous-tracé en cours, qui reste ouvert et choisi ; Entrée
// le finit aussi, puis oublie le tracé de travail : il reste dans le panneau, sans être montré, et le prochain tracé le
// remplace. Faux si la touche n'est pas pour eux.
bool CanvasWidget::pathEndKey(QKeyEvent* e)
{
    const bool enter = e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter, escape = e->key() == Qt::Key_Escape;
    if ((!enter && !escape) || (e->modifiers() & ~Qt::KeypadModifier) != Qt::NoModifier) return false;
    const int active = session_->activePath();
    const bool work = active >= 0 && session_->paths()[static_cast<size_t>(active)].work, saved = active >= 0 && !work;
    const Tool tool = tools_->tool;
    const auto told = qScopeGuard([this] { emit pathSelectionChanged(); });
    const auto forget = [&] {
        pathSel_.clear();
        anchorsHidden_ = -1;
        if (enter || work) session_->forgetPath();
        else session_->setActivePath(-1);
        session_->syncLayerPath(); // la forme du calque actif se montre toujours
        update();
    };
    if (penSub_ >= 0) {
        endPath();
        const int drawn = session_->activePath();
        if (enter && (tool == Tool::Pen || tool == Tool::CurvaturePen) && drawn >= 0 && session_->paths()[static_cast<size_t>(drawn)].work) forget();
        return true;
    }
    if (enter && work && (tool == Tool::Pen || (tool == Tool::FreeformPen && freeformAt_ == session_->history().index()))) {
        forget();
        return true;
    }
    if (escape && idleEscape()) return true; // la vue tournée, le plein écran et la sélection passent d'abord
    if (tool == Tool::PathSelection && !pathSel_.empty() && session_->editedPath() == active && (enter || saved)) {
        if (enter && active >= 0) forget(); // Entrée oublie aussi le tracé
        pathSel_.clear();
        update();
        return true;
    }
    // Sélection directe, des points choisis sur le tracé enregistré ou de travail : Entrée l'oublie (PhotoCraft #33499)
    if (enter && tool == Tool::DirectSelection && !pathSel_.empty() && session_->editedPath() >= 0) {
        forget();
        return true;
    }
    // Suppression de point, sur un tracé enregistré : Entrée l'oublie d'un coup, avec ses points choisis (PhotoCraft #33466)
    if (enter && putPathAway()) return true;
    // Ajout, Suppression, Conversion de point, sur un tracé enregistré : un premier Échap cache ses points, un second l'oublie
    if (escape && saved && (tool == Tool::AddAnchorPoint || tool == Tool::DeleteAnchorPoint || tool == Tool::ConvertPoint)) {
        if (!pathSel_.empty() || anchorsHidden_ != active) {
            pathSel_.clear();
            anchorsHidden_ = active;
            anchorsHiddenAt_ = -1;
            anchorsHiddenTool_ = tool;
            update();
        } else {
            forget();
        }
        return true;
    }
    // Plume libre, sur le tracé de travail : un premier Échap cache ses points jusqu'au prochain changement, un second l'oublie
    // comme Entrée (PhotoCraft #33955)
    if (escape && work && tool == Tool::FreeformPen && drag_ == Drag::None && showTargetPath_) {
        if (anchorsAway()) {
            forget();
        } else {
            anchorsHidden_ = active;
            anchorsHiddenAt_ = session_->history().index();
            anchorsHiddenTool_ = tool;
            update();
        }
        return true;
    }
    // … et sur le tracé du calque de forme actif : un premier Échap retire les points choisis, un second le cache (PhotoCraft #33102)
    if (escape && tool == Tool::AddAnchorPoint && active == Session::kLayerPath && showTargetPath_ && !pathLocked() && !shapePutAway()) {
        const img::Layer* l = session_->doc().activeLayer();
        if (!l || !l->shape) return false;
        if (pathSel_.empty()) shapeAway_ = l->uid, shapeAwayTool_ = tool;
        pathSel_.clear();
        pathSegment_.reset();
        updateCursorShape();
        update();
        return true;
    }
    return false;
}

uint64_t CanvasWidget::awayShape() const { return shapePutAway() ? shapeAway_ : 0; }

void CanvasWidget::putShapeAway(uint64_t layer)
{
    shapeAway_ = layer;
    shapeAwayTool_ = tools_->tool;
    shapeAwayAt_ = session_->history().index();
    if (!shapePutAway() || !pathSel_.empty()) shapeAway_ = 0; // une partie prise entre-temps la remontre
    if (!shapeAway_) return;
    updateCursorShape();
    update();
}

// Suppression de point d'ancrage : la forme du calque actif ne montre que son tracé jusqu'au premier clic sur elle, qui montre ses
// points ; les autres outils de tracé les montrent aussitôt, et ils le restent alors (PhotoCraft #33484)
void CanvasWidget::trackDrawnShape()
{
    const img::Layer* l = session_->doc().activeLayer();
    const uint64_t shape = l && l->shape ? l->uid : 0;
    if (tools_->tool == Tool::Pen || tools_->tool == Tool::FreeformPen || tools_->tool == Tool::CurvaturePen || tools_->tool == Tool::AddAnchorPoint ||
        tools_->tool == Tool::ConvertPoint || tools_->tool == Tool::PathSelection || tools_->tool == Tool::DirectSelection) drawnShape_ = shape;
    else if (drawnShape_ != shape) drawnShape_ = 0;
}

bool CanvasWidget::shapeUndrawn() const
{
    const img::Layer* l = session_->doc().activeLayer();
    return tools_->tool == Tool::DeleteAnchorPoint && session_->editedPath() == Session::kLayerPath && l && l->shape && l->uid != drawnShape_ && pathSel_.empty();
}

bool CanvasWidget::anchorsAway() const
{
    if (shapeUndrawn()) return true;
    return anchorsHidden_ >= 0 && anchorsHidden_ == session_->editedPath() && (anchorsHiddenAt_ < 0 || anchorsHiddenAt_ == session_->history().index());
}

bool CanvasWidget::shapePutAway() const
{
    if (!shapeAway_ || tools_->tool != shapeAwayTool_ || session_->activePath() != Session::kLayerPath) return false;
    // Un clic de la Sélection de tracé : jusqu'à une modification, un autre réglage ou des points choisis (PhotoCraft #27735)
    if (tools_->tool == Tool::PathSelection &&
        (tools_->pathAllLayers || !pathSel_.empty() || shapeAwayAt_ != session_->history().index() || session_->doc().selectedLayers().size() > 1)) return false;
    const img::Layer* l = session_->doc().activeLayer();
    return l && l->shape && l->uid == shapeAway_;
}

// Échap sans rien en cours (PhotoCraft) : la vue redevient droite, sinon le plein écran finit, sinon la sélection est
// retirée. Le Pinceau, le Crayon, le Pinceau de sélection, Déplacement, Déplacement basé sur le contenu et les quatre rectangles et
// ellipses de sélection la gardent (#17609, #33022, #20341, #28387, #33338, #33060)
bool CanvasWidget::idleEscape()
{
    if (compare_) { // avant la vue tournée, le plein écran et la sélection
        emit compareEndRequested();
        return true;
    }
    if (viewAngle_ != 0) {
        setViewAngle(0);
        return true;
    }
    if (screenMode_ == 2) { // pas avec les menus : Échap y agit comme en mode standard (PhotoCraft #31531)
        emit standardScreenRequested();
        return true;
    }
    static constexpr Tool kKeep[] = {Tool::Brush, Tool::Pencil, Tool::SelectionBrush, Tool::Move, Tool::ContentAwareMove, Tool::Lasso, Tool::Dodge, Tool::Blur, // PhotoCraft #34073, #33502, #33404
                                     Tool::RectMarquee, Tool::EllipseMarquee, Tool::SingleRowMarquee, Tool::SingleColumnMarquee};
    if (!session_->doc().hasSelection() || std::ranges::find(kKeep, tools_->tool) != std::end(kKeep)) return false;
    session_->deselect();
    return true;
}

// Le composant sous le pointeur, pour la Sélection de tracé : son contour, sinon son intérieur (la règle du tracé)
CanvasWidget::PathGrab CanvasWidget::componentAt(QPointF pos) const
{
    const img::Path* p = currentPath();
    return p ? componentAt(*p, session_->editedPath() == Session::kLayerPath, pos) : PathGrab{};
}

CanvasWidget::PathGrab CanvasWidget::componentAt(const img::Path& p, bool layer, QPointF pos) const
{
    if (const PathGrab g = pathHit(p, pos, false); g.part >= 0) return g;
    const QPointF d = toDoc(pos);
    const auto part = img::componentInside(p, {d.x(), d.y()}, layer);
    return part ? PathGrab{static_cast<int>(part->first), 0, 3} : PathGrab{};
}

// Maj en plus n'a pas été mesurée par PhotoCraft : l'appui reste celui de l'outil. Ctrl prête la Sélection de tracé à un outil
// de forme, Ctrl + Alt à une plume ou un outil de point qui n'est pas en train de dessiner (PhotoCraft #25463)
bool CanvasWidget::lendsPathSelection(Qt::KeyboardModifiers mods) const
{
    const Tool t = tools_->tool;
    if (ToolState::pathTool(t) && t != Tool::PathSelection && t != Tool::DirectSelection)
        return penSubpath() < 0 && !magnetic_ && drag_ != Drag::Freeform &&
               (mods & (Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier | Qt::MetaModifier)) == (Qt::ControlModifier | Qt::AltModifier);
    return ToolState::shapeTool(tools_->tool) && (mods & (Qt::ControlModifier | Qt::ShiftModifier | Qt::MetaModifier)) == Qt::ControlModifier;
}

// Échap ou un autre outil pendant le geste prêté : rien n'a bougé, aucun composant ne reste choisi
void CanvasWidget::lentPathCancel()
{
    if (!pathLent_) return;
    img::Path* p = currentPath();
    if (drag_ == Drag::PathEdit && pathMoved_ && p) {
        *p = pathStart_;
        if (pathCopied_) dropCopies(*p, pathSel_);
        session_->pathEdited(pathLabel_, false);
    }
    drag_ = Drag::None;
    pathLent_ = pathMoved_ = pathCopied_ = false;
    pathSel_.clear();
    session_->editPath(-1);
    emit pathSelectionChanged();
    updateCursorShape();
    update();
}

// Les calques où la Sélection de tracé et la Sélection directe cherchent une forme : les calques choisis seulement avec « Calques
// actifs » ; prêtées à un autre outil, elles ne lisent pas ce choix (PhotoCraft #13272, #33164)
std::vector<int> CanvasWidget::offeredShapes() const
{
    std::vector<int> out;
    if (!tools_->pathAllLayers && (tools_->tool == Tool::PathSelection || tools_->tool == Tool::DirectSelection)) out = session_->doc().selectedLayers();
    else
        for (int i = 0; i < session_->doc().layerCount(); ++i) out.push_back(i);
    std::ranges::sort(out);
    return out;
}

// Le calque de forme visible le plus haut dont le contour (à 6 points d'écran près) ou l'intérieur est en d. L'intérieur est
// celui d'un sous-tracé, ouvert ou non : un trou en fait partie (PhotoCraft pick_shape_at)
int CanvasWidget::shapeLayerAt(QPointF d, bool outline, bool everyLayer) const
{
    const img::Document& doc = session_->doc();
    const std::vector<int> offered = offeredShapes();
    for (int i = doc.layerCount() - 1; i >= 0; --i) {
        const img::Layer& l = doc.layer(i);
        if (!l.shape || !l.vmask || !doc.shown(i) || (!everyLayer && !std::ranges::binary_search(offered, i))) continue;
        QPainterPath edges;
        for (const img::Subpath& s : l.vmask->path.subpaths) {
            QPolygonF poly;
            for (const img::PathPoint& q : img::flatten(s, 0.25)) poly << QPointF(q.x, q.y);
            if (l.fill && poly.containsPoint(d, Qt::OddEvenFill)) return i;
            edges.addPolygon(poly);
            if (s.closed) edges.closeSubpath();
        }
        if (!outline) continue;
        QPainterPathStroker near;
        near.setWidth(12 / std::max(zoom_, 0.01));
        if (near.createStroke(edges).contains(d)) return i;
    }
    return -1;
}

// Clic de la Sélection directe hors des tracés qu'elle modifie : la forme d'un autre calque sous le pointeur, par son contour ou
// par son intérieur (pas un trou), rend ce calque actif, sans état d'historique. Le point ou le segment cliqué reste choisi, et
// un tracé enregistré choisi laisse la place, sauf quand le clic est aussi dans lui (PhotoCraft #33489)
void CanvasWidget::clickOtherShape(QPointF pos)
{
    const img::Document& doc = session_->doc();
    const QPointF d = toDoc(pos);
    int hit = -1;
    const std::vector<int> offered = offeredShapes();
    for (int i = doc.layerCount() - 1; i >= 0 && hit < 0; --i)
        if (const img::Layer& l = doc.layer(i); l.shape && l.vmask && doc.shown(i) && std::ranges::binary_search(offered, i) && pathHit(l.vmask->path, pos, false).part >= 0) hit = i;
    const bool edge = hit >= 0;
    if (!edge) {
        hit = shapeLayerAt(d, false);
        if (hit < 0 || !img::componentInside(doc.layer(hit).vmask->path, {d.x(), d.y()}, true)) return;
    }
    const img::Layer& l = doc.layer(hit);
    if (hit == doc.activeOrNone() || l.pixelsLocked() || (l.locks == img::LockPosition && !l.groupLocks)) return;
    const img::Path* target = session_->pathAt(session_->activePath());
    const bool both = !edge && session_->activePath() >= 0 && target && img::componentInside(*target, {d.x(), d.y()}, false);
    pathSel_.clear();
    session_->setActiveLayer(hit);
    if (both) return;
    session_->setActivePath(-1);
    session_->aimLayerPath();
    if (const PathGrab g = pathHit(pos, true); edge && currentPath() && (g.part == 0 || g.part == 4)) {
        const int n = static_cast<int>(currentPath()->subpaths[static_cast<size_t>(g.sub)].knots.size());
        pathSel_ = {{g.sub, g.knot}};
        if (g.part == 4) {
            pathSel_.insert({g.sub, (g.knot + 1) % n});
            pathSegment_ = std::pair{g.sub, g.knot};
        }
    }
    emit pathSelectionChanged();
    update();
}

// Le sous-tracé dont des points sont choisis, −1 si aucun ne l'est : la Sélection directe n'a ses lignes de point que sur un
// tracé du document choisi, au-dessus d'un calque de pixels RVB 8 bits visible et sans verrou, avec des points d'un seul
// sous-tracé au plus (PhotoCraft direct_menu_selection, #13210). Rien ailleurs, où le menu garde ses lignes du tracé entier.
std::optional<int> CanvasWidget::directMenuSubpath() const
{
    const img::Document& doc = session_->doc();
    const img::Layer* l = doc.activeLayer();
    const int active = session_->activePath();
    if (doc.color.format.mode != img::ColorMode::Rgb || doc.color.format.sample != img::SampleType::U8 || active < 0 || session_->editedPath() != active || !currentPath() || penSub_ >= 0) return std::nullopt;
    if (!l || !l->hasPixels() || l->text || l->shape || l->smart || l->background || l->allLocks() || !doc.shown(doc.active())) return std::nullopt;
    if (pathSegment_ || pathSel_.empty()) return -1; // un segment choisi ne montre pas ses points
    const int sub = pathSel_.begin()->first;
    for (const auto& [si, ki] : pathSel_)
        if (si != sub || si >= static_cast<int>(currentPath()->subpaths.size())) return std::nullopt;
    return sub;
}

// Paramètre d'un point du segment qui part de `from`, un demi-pixel du document avant son arrivée ; le milieu s'il est plus court
static double justBeforeEnd(const img::Subpath& s, size_t from)
{
    const img::PathPoint end = s.knots[from + 1].anchor;
    double low = 0, high = 1;
    for (int i = 0; i < 40; ++i) {
        const double t = (low + high) / 2;
        const img::PathPoint q = img::segmentPoint(s, from, t);
        (std::hypot(q.x - end.x, q.y - end.y) > 0.5 ? low : high) = t;
    }
    return low == 0 ? 0.5 : (low + high) / 2;
}

std::optional<CanvasWidget::PointRow> CanvasWidget::pointRow(QPointF docPos) const
{
    const img::Path* p = currentPath();
    const Tool tool = tools_->tool;
    std::optional<int> chosen;
    switch (tool) {
    case Tool::AddAnchorPoint: case Tool::DeleteAnchorPoint: case Tool::ConvertPoint: case Tool::FreeformPen: case Tool::CurvaturePen: break;
    case Tool::Pen: // seulement en mode Tracé, rien en cours, Ajout/Suppr. auto. (sans elle, la plume ne voit pas les points)
        if (!tools_->penShape && penSub_ < 0 && tools_->autoAddDelete) break;
        return std::nullopt;
    case Tool::DirectSelection:
        chosen = directMenuSubpath();
        if (chosen) break;
        return std::nullopt;
    default: return std::nullopt;
    }
    PathGrab g = pathHit(fromDoc(docPos), tool == Tool::DirectSelection);
    if (!p || (g.part != 0 && g.part != 4)) return std::nullopt;
    if (const img::Subpath& s = p->subpaths[static_cast<size_t>(g.sub)]; tool == Tool::Pen && !s.closed) {
        // Un sous-tracé ouvert : seulement dans un tracé du document dont aucun point n'est choisi. Un bout s'y retire ; un
        // autre point en ajoute un juste avant lui (PhotoCraft #27734)
        const int edited = session_->editedPath();
        if (edited < 0 || !pathSel_.empty()) return std::nullopt;
        size_t knots = 0;
        for (const img::Subpath& sub : p->subpaths) knots += sub.knots.size();
        if (knots <= 1 && session_->paths()[static_cast<size_t>(edited)].work) return std::nullopt;
        if (g.part == 0 && g.knot > 0 && g.knot + 1 < static_cast<int>(s.knots.size())) g = {g.sub, g.knot - 1, 4, justBeforeEnd(s, static_cast<size_t>(g.knot) - 1)};
    }
    if (g.part == 0 && chosen && *chosen != g.sub) {
        // Un point caché compte pour le segment à côté : un point s'y ajoute à l'endroit du clic, à un demi-point d'écran de
        // l'ancrage au moins (PhotoCraft #25563)
        const auto cut = img::splitBesideAnchor(p->subpaths[static_cast<size_t>(g.sub)], static_cast<size_t>(g.knot), {docPos.x(), docPos.y()}, 0.5 / std::max(zoom_, 0.01));
        if (!cut) return std::nullopt;
        g = {g.sub, static_cast<int>(cut->first), 4, cut->second};
    }
    // Plume, sans point choisi, sur un coin d'un calque de forme d'un seul composant : un point s'ajoute juste avant lui, au
    // bout du segment qui y arrive (PhotoCraft #27727)
    if (const img::Layer* l = session_->doc().activeLayer(); g.part == 0 && tool == Tool::Pen && l && l->shape && session_->editedPath() == Session::kLayerPath &&
                                                             pathSel_.empty() && p->subpaths.size() == 1) {
        const int n = static_cast<int>(p->subpaths[0].knots.size());
        g = {g.sub, (g.knot + n - 1) % n, 4, 0.99};
    }
    return PointRow{g, g.part == 0};
}

std::optional<bool> CanvasWidget::pointRowAt(QPointF docPos) const
{
    const auto row = pointRow(docPos);
    return row ? std::optional(row->remove) : std::nullopt;
}

int CanvasWidget::pointMenuSubpath(QPointF docPos) const
{
    if (tools_->tool != Tool::DirectSelection) return -1;
    const auto row = pointRow(docPos);
    return row && row->remove ? row->at.sub : -1;
}

// Le seul point d'un masque vectoriel ne se retire pas : vide, le masque montrerait tout (PhotoCraft)
bool CanvasWidget::lastMaskKnot(const img::Path& p)
{
    const img::Layer* l = session_->doc().activeLayer();
    size_t knots = 0;
    for (const img::Subpath& s : p.subpaths) knots += s.knots.size();
    if (session_->editedPath() != Session::kLayerPath || !l || l->shape || knots > 1) return false;
    emit message(tr("Impossible de supprimer le seul point d'ancrage d'un masque vectoriel."));
    return true;
}

void CanvasWidget::editPointAt(QPointF docPos)
{
    const auto row = pointRow(docPos);
    if (!row) return;
    const PathGrab& g = row->at;
    img::Path* p = currentPath();
    if (row->remove && lastMaskKnot(*p)) return;
    penEnd();
    pathSegment_.reset();
    pathSel_.clear();
    if (row->remove) {
        img::Subpath& s = p->subpaths[static_cast<size_t>(g.sub)];
        img::deleteKnot(s, static_cast<size_t>(g.knot));
        // Aucun point choisi, seulement le segment qui prend sa place ; le bout d'un tracé ouvert n'en laisse pas (PhotoCraft #33386)
        const int n = static_cast<int>(s.knots.size());
        const Tool t = tools_->tool;
        if ((t == Tool::DirectSelection || t == Tool::ConvertPoint || t == Tool::AddAnchorPoint) && n > 1 && (s.closed || (g.knot > 0 && g.knot < n))) {
            const int before = (g.knot + n - 1) % n;
            pathSegment_ = {g.sub, before};
            pathSel_ = {{g.sub, before}, {g.sub, (before + 1) % n}};
        }
        img::dropEmptySubpaths(*p);
    } else {
        pathSel_ = {{g.sub, static_cast<int>(img::insertKnot(p->subpaths[static_cast<size_t>(g.sub)], static_cast<size_t>(g.knot), g.t))}};
    }
    session_->pathEdited(row->remove ? tr("Supprimer le point d'ancrage") : tr("Ajouter un point d'ancrage"));
    emit pathSelectionChanged();
    update();
}

std::vector<int> CanvasWidget::selectedComponents() const
{
    std::vector<int> subs;
    if (const img::Path* p = currentPath())
        for (const auto& [si, ki] : pathSel_) {
            if (si < 0 || si >= static_cast<int>(p->subpaths.size()) || (!subs.empty() && subs.back() >= si)) continue;
            const auto [first, last] = p->componentOf(static_cast<size_t>(si));
            for (size_t i = first; i < last; ++i) subs.push_back(static_cast<int>(i));
        }
    return subs;
}

void CanvasWidget::selectComponents(int first, int count)
{
    const img::Path* p = currentPath();
    pathSel_.clear();
    for (int si = first; p && si < first + count && si < static_cast<int>(p->subpaths.size()); ++si)
        for (int ki = 0; ki < static_cast<int>(p->subpaths[static_cast<size_t>(si)].knots.size()); ++ki) pathSel_.insert({si, ki});
    emit pathSelectionChanged();
    update();
}

void CanvasWidget::setSelectedSubpathsOp(img::PathOp op)
{
    img::Path* p = currentPath();
    if (!p || pathSel_.empty()) return;
    bool changed = false;
    for (int si : selectedComponents()) { // le premier composant combine toujours : il garde son opération
        img::Subpath& s = p->subpaths[static_cast<size_t>(si)];
        if (si > 0 && s.op != op && s.op != img::PathOp::Join) {
            s.op = op;
            changed = true;
        }
    }
    if (changed) session_->pathEdited(tools_->tool == Tool::PathSelection ? tr("Définir l'opération") : tr("Modifier l'opération du tracé")); // (PhotoCraft #13290)
}

// Les composants choisis : les sous-tracés dont un point est choisi
static std::vector<size_t> chosenSubpaths(const std::set<std::pair<int, int>>& sel)
{
    std::vector<size_t> subs;
    for (const auto& [si, ki] : sel)
        if (si >= 0 && (subs.empty() || subs.back() != static_cast<size_t>(si))) subs.push_back(static_cast<size_t>(si));
    return subs;
}

// Plumes en mode Forme : un nouveau sous-tracé crée un calque de forme, sauf s'il s'ajoute au calque de forme
// choisi (opération autre que « Nouveau calque », comme les outils de forme)
bool CanvasWidget::penStartsShapeLayer()
{
    if (!tools_->penShape) return false;
    const img::Layer* l = session_->doc().activeLayer();
    const bool intoShape = l && l->shape && l->vmask && !tools_->shape.newLayer;
    if (intoShape) {
        session_->aimLayerPath();
        return false;
    }
    return true;
}

bool CanvasWidget::alignSelectedSubpaths(int group, int index)
{
    img::Path* p = currentPath();
    if (!p || pathSel_.empty()) return false;
    const std::vector<size_t> subs = chosenSubpaths(pathSel_);
    const auto how = static_cast<img::PathAlign>(std::clamp(index, 0, 5));
    bool moved = false;
    QString label;
    if (group == 0) {
        const QRect r = session_->docRect();
        const std::array<double, 4> canvas{static_cast<double>(r.left()), static_cast<double>(r.top()), static_cast<double>(r.right() + 1),
                                           static_cast<double>(r.bottom() + 1)};
        moved = img::alignSubpaths(*p, subs, how, tools_->pathAlignToCanvas ? &canvas : nullptr);
        label = tr("Aligner les composants");
    } else if (group == 1) {
        moved = img::distributeSubpaths(*p, subs, how);
        label = tr("Répartir les composants");
    } else {
        moved = img::distributeSpacing(*p, subs, index == 0);
        label = tr("Répartir les composants");
    }
    if (moved) session_->pathEdited(label);
    update();
    return moved;
}

bool CanvasWidget::arrangeSelectedSubpaths(int how)
{
    img::Path* p = currentPath();
    if (!p || pathSel_.empty()) return false;
    const std::vector<size_t> subs = chosenSubpaths(pathSel_);
    const img::Path before = *p;
    const std::vector<size_t> at = img::arrangeSubpaths(*p, subs, how);
    if (*p == before) return false;
    // La sélection suit les composants déplacés
    std::set<std::pair<int, int>> next;
    for (const auto& [si, ki] : pathSel_) {
        const auto it = std::find(subs.begin(), subs.end(), static_cast<size_t>(si));
        if (it != subs.end()) next.insert({static_cast<int>(at[static_cast<size_t>(it - subs.begin())]), ki});
    }
    pathSel_ = std::move(next);
    static const char* labels[4] = {"Mettre la forme au premier plan", "Avancer la forme", "Reculer la forme", "Mettre la forme à l'arrière-plan"};
    session_->pathEdited(tr(labels[std::clamp(how, 0, 3)]));
    update();
    return true;
}

// Suppr sans point ni composant choisi (PhotoCraft) : le tracé visé s'en va, jamais le calque. Le tracé de travail pour les
// Plumes et les deux Sélections, un tracé enregistré pour les deux Sélections, un masque vectoriel pour la Sélection directe ;
// le tracé d'un calque de forme reste.
bool CanvasWidget::clearsWorkPath() const
{
    const int chosen = session_->chosenPath();
    const img::Layer* l = session_->doc().activeLayer();
    return l && l->hasPixels() && !session_->targetLocked() && chosen >= 0 && session_->paths()[static_cast<size_t>(chosen)].work && !session_->doc().hasSelection() && !session_->inQuickMask() &&
           session_->allColorsTargeted() && penSub_ < 0 && pathSel_.empty() && !session_->editingMask() && !session_->editingVectorMask();
}

bool CanvasWidget::deleteDrawnPath(bool press)
{
    const int chosen = session_->chosenPath();
    if (!ToolState::shapeTool(tools_->tool) || tools_->shape.mode != ToolState::ShapeMode::Path || drag_ != Drag::None || chosen < 0 ||
        !session_->paths()[static_cast<size_t>(chosen)].work || !showTargetPath_ || penSub_ >= 0 || isTransforming() || session_->doc().hasSelection() ||
        session_->inQuickMask() || session_->alphaTarget() >= 0 || !session_->allColorsTargeted() || session_->editingMask() || session_->editingVectorMask())
        return false;
    if (!press) return true;
    img::Path* p = session_->pathAt(chosen);
    // Toute autre retouche du tracé, Annuler compris, n'y laisse plus de forme juste dessinée
    const bool drawn = drawnWork_ && drawnWork_->first == *p;
    const size_t first = drawn ? drawnWork_->second : 0;
    drawnWork_.reset();
    pathSel_.clear();
    if (first > 0) {
        p->subpaths.resize(first);
        session_->pathEdited(tr("Supprimer la sélection"));
    } else {
        session_->deletePath(chosen, drawn ? tr("Supprimer la sélection") : tr("Supprimer le tracé"));
    }
    emit pathSelectionChanged();
    update();
    return true;
}

bool CanvasWidget::deletePathByKey(bool press)
{
    if (drag_ != Drag::None || isTransforming() || isEditingText()) return false;
    if (!ToolState::pathTool(tools_->tool) || (pathSel_.empty() && !deletableTargetPath())) {
        if (!clearsWorkPath()) return deleteDrawnPath(press);
        if (press && !deleteDrawnPath()) session_->deletePath(session_->chosenPath(), tr("Supprimer la sélection")); // comme Édition › Effacer
        return true;
    }
    if (press && !deleteSelectedPathParts() && deletableTargetPath()) {
        session_->deletePath(session_->toolPath(), tr("Supprimer le tracé"));
        update();
    }
    return true;
}

bool CanvasWidget::deletableTargetPath() const
{
    const int active = session_->toolPath();
    if (penSub_ >= 0 || !pathSel_.empty() || session_->isTransforming() || !showTargetPath_ || !session_->pathAt(active)) return false;
    const Tool t = tools_->tool;
    // Ajout, Suppression et Conversion de point suivent la Sélection directe (PhotoCraft #33040, #33113)
    if (picksSegments(t)) return active >= 0 || !session_->doc().activeLayer()->shape;
    if (active < 0) return false;
    return t == Tool::PathSelection ||
           (session_->paths()[static_cast<size_t>(active)].work && (t == Tool::Pen || t == Tool::FreeformPen || t == Tool::CurvaturePen));
}

std::set<std::pair<int, int>> CanvasWidget::selectedSegment() const
{
    const img::Path* p = pathSegment_ ? currentPath() : nullptr;
    if (!p) return {};
    const auto [si, ki] = *pathSegment_;
    const int n = si >= 0 && si < static_cast<int>(p->subpaths.size()) ? static_cast<int>(p->subpaths[static_cast<size_t>(si)].knots.size()) : 0;
    if (ki < 0 || ki >= n) return {};
    const std::set<std::pair<int, int>> ends{{si, ki}, {si, (ki + 1) % n}};
    return pathSel_ == ends ? ends : std::set<std::pair<int, int>>{};
}

bool CanvasWidget::deleteSelectedPathParts()
{
    img::Path* p = currentPath();
    if (!p || pathSel_.empty()) return false;
    if (pathRefused()) return true;
    // Un segment cliqué (Sélection directe, ou Ctrl avec Ajout et Suppression de point) : le segment seul s'en va, ses points restent (PhotoCraft delete_segment ;
    // l'état d'historique garde le nom que PhotoCraft lui donne)
    if (picksSegments(tools_->tool) && pathSegment_) {
        const auto [si, ki] = *pathSegment_;
        if (!selectedSegment().empty()) {
            if (!liveShapeEditAllowed(tr("Supprimer le point d'ancrage"))) return true;
            p = currentPath();
            if (!p) return true;
            std::string why;
            img::Path edited = *p;
            if (!img::deleteSegment(edited, static_cast<size_t>(si), static_cast<size_t>(ki), &why)) {
                emit message(QString::fromStdString(why));
                return true;
            }
            dropLiveShape();
            p = currentPath();
            const size_t before = p->subpaths.size();
            *p = std::move(edited);
            pathSel_.clear();
            pathSegment_.reset();
            penSub_ = -1;
            // Sélection directe : ce qui reste du sous-tracé, ses deux moitiés s'il s'est coupé, est choisi, et le Suppr suivant
            // l'enlève. Rien si c'est tout un tracé qui ne peut pas rester vide : ce Suppr-là enlève le tracé (PhotoCraft #33483)
            const size_t now = p->subpaths.size(), rest = now > before ? 2 : now == before ? 1 : 0;
            const int target = session_->editedPath();
            const bool keeps = target >= 0 && !session_->paths()[static_cast<size_t>(target)].work;
            if (tools_->tool == Tool::DirectSelection && (keeps || rest < now))
                for (size_t sub = static_cast<size_t>(si); sub < std::min(now, static_cast<size_t>(si) + rest); ++sub)
                    for (int k = 0; k < static_cast<int>(p->subpaths[sub].knots.size()); ++k) pathSel_.insert({static_cast<int>(sub), k});
            emit pathSelectionChanged();
            session_->pathEdited(tr("Supprimer le point d'ancrage"));
            update();
            return true;
        }
    }
    pathSegment_.reset();
    // Plume de courbure : la courbe se referme sur les points retirés. Tous choisis, le tracé de travail, la forme ou le
    // masque vectoriel s'en va d'un bloc ; un tracé enregistré reste, vide (PhotoCraft #33124)
    if (tools_->tool == Tool::CurvaturePen && penSub_ < 0) {
        size_t knots = 0;
        for (const img::Subpath& s : p->subpaths) knots += s.knots.size();
        const int target = session_->editedPath();
        if (knots <= pathSel_.size() && (target == Session::kLayerPath || session_->paths()[static_cast<size_t>(target)].work)) {
            pathSel_.clear();
            if (target != Session::kLayerPath) session_->deletePath(target, tr("Supprimer le tracé"));
            else if (session_->doc().activeLayer()->shape) session_->withLayerAlone(session_->doc().active(), [this] { session_->removeLayer(); });
            else session_->deletePath(target);
            emit pathSelectionChanged();
            update();
            return true;
        }
        if (!liveShapeEditAllowed(tr("Supprimer le point d'ancrage"))) return true;
        p = currentPath();
        if (!p) return true;
        dropLiveShape();
        std::set<int> touched;
        for (auto it = pathSel_.rbegin(); it != pathSel_.rend(); ++it) {
            const auto [si, ki] = *it;
            if (si < 0 || si >= static_cast<int>(p->subpaths.size())) continue;
            img::deleteKnot(p->subpaths[static_cast<size_t>(si)], static_cast<size_t>(ki));
            touched.insert(si);
        }
        for (const int si : touched) updateCurvature(p->subpaths[static_cast<size_t>(si)]);
        img::dropEmptySubpaths(*p);
        pathSel_.clear();
        emit pathSelectionChanged();
        session_->pathEdited(tr("Supprimer le point d'ancrage"));
        update();
        return true;
    }
    // Une forme dynamique demande d'abord, comme pour l'outil Suppression ; Oui retire tous les points choisis (PhotoCraft #27026)
    if (tools_->tool != Tool::PathSelection) {
        if (!liveShapeEditAllowed(tr("Supprimer le point d'ancrage"))) return true;
        p = currentPath();
        if (!p) return true;
        dropLiveShape();
    }
    std::vector<int> left;
    bool gone = false; // un sous-tracé entier s'en va : « Supprimer la sélection », comme dans Photoshop
    // Sélection de tracé : les sous-tracés entiers ; Sélection directe : les points choisis
    if (tools_->tool == Tool::PathSelection) {
        std::set<int> subs;
        for (const auto& [si, ki] : pathSel_) subs.insert(si);
        img::eraseSubpaths(*p, [&](size_t i) { return subs.contains(static_cast<int>(i)); });
    } else {
        std::map<int, size_t> chosen;
        for (const auto& [si, ki] : pathSel_)
            if (si >= 0 && si < static_cast<int>(p->subpaths.size())) ++chosen[si];
        gone = std::ranges::any_of(chosen, [&](const auto& c) { return c.second == p->subpaths[static_cast<size_t>(c.first)].knots.size(); });
        left = img::deleteKnotsAndSegments(*p, pathSel_);
    }
    pathSel_.clear();
    penEnd(!p->empty());
    // Ce qui reste des sous-tracés touchés est choisi : le Suppr suivant l'enlève. Quand c'est tout un tracé qui ne peut pas
    // rester vide, rien ne l'est, et ce Suppr-là enlève le tracé (PhotoCraft #33084)
    const int edited = session_->editedPath();
    const bool saved = edited >= 0 && !session_->paths()[static_cast<size_t>(edited)].work;
    if ((tools_->tool == Tool::DirectSelection || tools_->tool == Tool::AddAnchorPoint) && (saved || left.size() < p->subpaths.size()))
        for (const int si : left)
            for (int ki = 0; ki < static_cast<int>(p->subpaths[static_cast<size_t>(si)].knots.size()); ++ki) pathSel_.insert({si, ki});
    emit pathSelectionChanged();
    session_->pathEdited(tools_->tool == Tool::PathSelection ? tr("Supprimer le tracé") : gone ? tr("Supprimer la sélection") : tr("Supprimer le point d'ancrage"));
    update();
    return true;
}

bool CanvasWidget::cutPathParts(const std::function<void()>& copy)
{
    if (!currentPath() || pathSel_.empty()) return false;
    if (!selectedSegment().empty()) {
        emit message(tr("La coupe d'un segment de tracé n'est pas encore possible. Sélectionnez plutôt ses points d'ancrage."));
        return false;
    }
    const int target = session_->editedPath();
    const bool layerPath = target == Session::kLayerPath;
    if (layerPath && session_->doc().activeLayer()->pixelsLocked()) {
        emit message(tr("Impossible de couper le tracé : le calque est verrouillé."));
        return false;
    }
    img::Path after = *currentPath();
    const std::vector<int> left = img::deleteKnotsAndSegments(after, pathSel_);
    if (after.empty() && layerPath) {
        emit message(tr("Impossible de couper le dernier composant d'une forme ou d'un masque vectoriel."));
        return false;
    }
    if (!liveShapeEditAllowed(tr("Couper le tracé"))) return false;
    copy();
    dropLiveShape();
    pathSel_.clear();
    pathSegment_.reset();
    penEnd(!after.empty());
    const QString label = tr("Couper le tracé");
    if (after.empty() && target >= 0 && session_->paths()[static_cast<size_t>(target)].work) {
        session_->deletePath(target, label); // un tracé enregistré reste dans la liste, vide
    } else {
        *currentPath() = std::move(after);
        for (const int si : left)
            for (int ki = 0; ki < static_cast<int>(currentPath()->subpaths[static_cast<size_t>(si)].knots.size()); ++ki) pathSel_.insert({si, ki});
        session_->pathEdited(label);
    }
    emit pathSelectionChanged();
    update();
    return true;
}

// Plume de courbure (PhotoCraft, vector/edit.rs). Conserver les tangentes des sommets déjà édités.
// Chaque point lisse prend la direction de la corde voisine, avec une longueur propre à chaque côté.
static void curveThrough(img::Subpath& s)
{
    auto& knots = s.knots;
    const size_t n = knots.size();
    const auto distance = [](img::PathPoint a, img::PathPoint b) { return std::hypot(b.x - a.x, b.y - a.y); };
    const auto handle = [&](img::PathPoint anchor, img::PathPoint a, img::PathPoint b, double length) {
        const double norm = distance(a, b);
        if (norm < 1e-12) return anchor;
        return img::PathPoint{anchor.x + (b.x - a.x) / norm * length, anchor.y + (b.y - a.y) / norm * length};
    };
    for (size_t i = 0; i < n; ++i) {
        auto& k = knots[i];
        if (!k.smooth) continue;
        k.in = k.out = k.anchor;
        if (n < 3 || (!s.closed && (i == 0 || i + 1 == n))) continue;
        const auto prev = knots[(i + n - 1) % n].anchor, next = knots[(i + 1) % n].anchor;
        const auto from = distance(prev, next) < 1e-12 ? k.anchor : prev;
        k.in = handle(k.anchor, next, from, distance(prev, k.anchor) / 3);
        k.out = handle(k.anchor, from, next, distance(k.anchor, next) / 3);
    }
    // Une extrémité vise la tangente la plus proche du point voisin.
    if (!s.closed && n >= 3) {
        auto& first = knots.front();
        auto& last = knots.back();
        if (first.smooth) first.out = handle(first.anchor, first.anchor, knots[1].in, distance(first.anchor, knots[1].anchor) / 3);
        if (last.smooth) last.in = handle(last.anchor, last.anchor, knots[n - 2].out, distance(last.anchor, knots[n - 2].anchor) / 3);
    }
}

// Un tracé repris garde ses `kept` premiers points : la courbe repart de son bout, dont seule la tangente de sortie change,
// et à la fermeture la tangente d'entrée du premier point, alignée sur sa sortie (PhotoCraft, carried_handles)
void CanvasWidget::updateCurvature(img::Subpath& s, size_t kept)
{
    kept = std::min(kept, s.knots.size());
    if (kept == 0) return curveThrough(s);
    const std::vector<img::Knot> was(s.knots.begin(), s.knots.begin() + static_cast<std::ptrdiff_t>(kept));
    const size_t last = kept - 1;
    const bool extended = s.knots.size() > kept;
    if (s.closed) {
        curveThrough(s);
    } else if (extended) {
        img::Subpath run;
        run.knots.assign(s.knots.begin() + static_cast<std::ptrdiff_t>(last), s.knots.end());
        curveThrough(run);
        std::copy(run.knots.begin(), run.knots.end(), s.knots.begin() + static_cast<std::ptrdiff_t>(last));
    }
    for (size_t i = 0; i < kept; ++i) {
        img::Knot& k = s.knots[i];
        const bool keepIn = !(s.closed && i == 0), keepOut = !(extended && i == last);
        if (keepIn) k.in = was[i].in;
        else if (!k.smooth) k.in = k.anchor;
        if (keepOut) k.out = was[i].out;
        else if (!k.smooth) k.out = k.anchor;
        if (keepIn || !keepOut || !k.smooth) continue;
        std::vector<img::PathPoint> toward{k.out};
        if (i + 1 < kept) toward.insert(toward.end(), {was[i + 1].in, s.knots[i + 1].anchor});
        const double reach = std::hypot(k.in.x - k.anchor.x, k.in.y - k.anchor.y);
        for (const img::PathPoint& from : toward) {
            const double dx = k.anchor.x - from.x, dy = k.anchor.y - from.y, len = std::hypot(dx, dy);
            if (len <= 1e-9) continue;
            k.in = {k.anchor.x + dx / len * reach, k.anchor.y + dy / len * reach};
            break;
        }
    }
}

static img::PathPoint penShifted(img::PathPoint from, img::PathPoint at)
{
    const double dx = at.x - from.x, dy = at.y - from.y, turn = std::round(std::atan2(dy, dx) / (M_PI / 4)) * (M_PI / 4);
    const double x = std::round(std::cos(turn)), y = std::round(std::sin(turn)), shorter = std::min(std::abs(dx), std::abs(dy));
    if (dx == 0 && dy == 0) return at;
    if (x == 0) return {from.x, at.y};
    if (y == 0) return {at.x, from.y};
    return {from.x + std::copysign(shorter, dx), from.y + std::copysign(shorter, dy)};
}

// Un segment dont les deux tangentes sont rentrées
static bool straightSegment(const img::Path& path, int sub, int knot)
{
    const auto& knots = path.subpaths[static_cast<size_t>(sub)].knots;
    const img::Knot &a = knots[static_cast<size_t>(knot)], &b = knots[static_cast<size_t>(knot + 1) % knots.size()];
    const auto near = [](img::PathPoint p, img::PathPoint q) { return std::hypot(p.x - q.x, p.y - q.y) <= 1e-9; };
    return near(a.out, a.anchor) && near(b.in, b.anchor);
}

void CanvasWidget::pathPress(QPointF pos, QPointF docPos, Qt::KeyboardModifiers mods)
{
    pathLent_ = lendsPathSelection(mods);
    const Tool tool = pathLent_ ? Tool::PathSelection : tools_->tool;
    img::PathPoint at{docPos.x(), docPos.y()};
    const bool leftSel = std::exchange(penLeftSel_, false); // le point choisi l'est d'un tracé fini, pas d'un clic
    pathMoved_ = false;
    pathNewKnot_ = pathOutOnly_ = pathAdded_ = pathRetract_ = pathClosing_ = pathPulled_ = pathConverted_ = false;
    pathDuplicate_ = pathCopied_ = pathStill_ = false;
    pathGrab_ = {};
    pathLabel_.clear();
    pathLiveAsk_ = false;
    const bool segmentWas = std::exchange(pathSegment_, std::nullopt).has_value(); // un segment était choisi seul
    pathMissed_ = false;
    drag_ = Drag::PathEdit;
    // Ctrl avec une Plume : la Sélection directe, le temps du clic
    const bool direct = tool == Tool::DirectSelection || ((tool == Tool::Pen || tool == Tool::FreeformPen || tool == Tool::CurvaturePen ||
                                                          tool == Tool::AddAnchorPoint || tool == Tool::DeleteAnchorPoint || tool == Tool::ConvertPoint) &&
                                                         (mods & Qt::ControlModifier)) ||
                        (tool == Tool::PathSelection && !pathLent_ && (mods & (Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier)) == Qt::ControlModifier);
    const bool hidden = tool == Tool::DeleteAnchorPoint && anchorsAway() && anchorsHidden_ >= 0;
    anchorsHidden_ = -1;
    // La Sélection de tracé prend le tracé d'un texte par sa ligne, le temps du geste : il se déplace avec son texte (aide
    // d'Adobe, « Déplacement d'un tracé avec du texte »). Ce qu'elle choisissait d'autre ne l'est plus
    tools_->typePathMoves = false;
    if (tool == Tool::PathSelection && !direct && !pathLent_ && showTargetPath_ && session_->activePath() == -1 && session_->hasTypePath())
        if (const img::Path* typed = session_->pathAt(Session::kLayerPath); typed && pathHit(*typed, pos, false).part >= 0) {
            pathSel_.clear();
            session_->editPath(-1);
            tools_->typePathMoves = true;
        }
    aimPath(pos, tool, direct, mods);
    // Suppression de point, points cachés : le premier clic sur l'un d'eux le choisit et les montre (PhotoCraft #12769, #33484)
    const bool undrawn = !direct && tool == Tool::DeleteAnchorPoint && (hidden || shapeUndrawn());
    img::Path* p = currentPath();
    if (p) pathStart_ = *p;
    pathBefore_ = pathSel_;
    // Un appui sur sa propre forme choisit à nouveau le tracé qu'un clic avait désélectionné (PhotoCraft #27735)
    if (tool == Tool::PathSelection && !direct && shapePutAway() &&
        (componentAt(pos).part >= 0 || shapeLayerAt(docPos) == session_->doc().activeOrNone())) shapeAway_ = 0;
    if (!direct && tool != Tool::PathSelection && session_->editedPath() == Session::kLayerPath && shapePutAway()) { // Échap a caché ce tracé
        drag_ = Drag::None;
        return;
    }

    if (tool == Tool::PathSelection && !direct && componentAt(pos).part < 0) {
        // Hors des composants du tracé choisi : le calque de forme sous le pointeur devient actif, et son tracé avec lui
        // (prêtée à un outil de forme : seulement si l'appui tombe sur un de ses composants, pas dans un trou)
        const int hit = shapeLayerAt(docPos);
        if (hit >= 0 && (hit != session_->doc().activeOrNone() || session_->editedPath() != Session::kLayerPath) &&
            (!pathLent_ || componentAt(session_->doc().layer(hit).vmask->path, true, pos).part >= 0)) {
            pathSel_.clear();
            if (hit != session_->doc().activeOrNone()) session_->setActiveLayer(hit);
            // Un tracé enregistré choisi laisse la place à la forme ; celui de travail le reste, sauf pour l'outil prêté
            // (PhotoCraft untarget_saved_path_off, target_pressed_shape)
            const int chosen = session_->activePath();
            if (pathLent_ || chosen < 0 || !session_->paths()[static_cast<size_t>(chosen)].work) {
                session_->setActivePath(-1);
                session_->aimLayerPath();
            }
            p = currentPath();
            if (p) pathStart_ = *p;
        }
    }
    const auto told = qScopeGuard([this] { emit pathSelectionChanged(); });
    if (tool == Tool::PathSelection || direct) {
        PathGrab g = direct ? pathHit(pos, true) : componentAt(pos);
        // Ctrl avec la Plume saisit aussi la sortie du point d'avant, qu'elle montre (PhotoCraft #24011)
        if (direct && g.part != 1 && g.part != 2 && p)
            for (const PathGrab& shown : penHandles()) {
                const img::Knot& k = p->subpaths[static_cast<size_t>(shown.sub)].knots[static_cast<size_t>(shown.knot)];
                const img::PathPoint& at = shown.part == 1 ? k.in : k.out;
                if (QLineF(fromDoc(QPointF(at.x, at.y)), pos).length() > 5) continue;
                g = shown;
                break;
            }
        if (g.part < 0) {
            // Clic dans le vide : plus aucun point choisi ; la Sélection directe commence un rectangle
            if (!(mods & Qt::ShiftModifier)) pathSel_.clear();
            // Ctrl prête la Sélection directe à Conversion de point, son rectangle compris (PhotoCraft #12741)
            drag_ = (tool == Tool::DirectSelection || tool == Tool::ConvertPoint) && (p || session_->shownWorkPath(true) >= 0) ? Drag::PathMarquee : tool == Tool::PathSelection && !direct ? Drag::PathClick : Drag::None;
            pathMissed_ = tool == Tool::DirectSelection && penSub_ < 0;
            pathMarqueeBase_ = pathSel_;
            pathMarqueeTarget_ = session_->editedPath();
            currentDoc_ = docPos;
            update();
            return;
        }
        if (session_->editedPath() == Session::kLayerPath) shapeAway_ = 0; // une partie de la forme prise la remontre
        pathGrab_ = g;
        pathLiveAsk_ = direct && editingLiveShape();
        const auto& knots = p->subpaths[static_cast<size_t>(g.sub)].knots;
        if (!direct) {
            if ((mods & Qt::ShiftModifier) && pathSel_.count({g.sub, 0})) { // Maj sur un composant choisi : il ne l'est plus
                const auto [first, last] = p->componentOf(static_cast<size_t>(g.sub));
                std::erase_if(pathSel_, [&](const std::pair<int, int>& k) { return k.first >= static_cast<int>(first) && k.first < static_cast<int>(last); });
                drag_ = Drag::None;
                update();
                return;
            }
            // Tout le composant ; Maj ajoute ; Alt + glisser déplace une copie des sous-tracés choisis (pathDrag)
            pathOnSelected_ = pathSel_.count({g.sub, 0}) > 0;
            if (!(mods & Qt::ShiftModifier) && !pathOnSelected_) pathSel_.clear();
            pathDuplicate_ = (mods & Qt::AltModifier) && !(mods & (Qt::ShiftModifier | Qt::ControlModifier)) && !tools_->typePathMoves;
            const auto [first, last] = p->componentOf(static_cast<size_t>(g.sub));
            for (size_t si = first; si < last; ++si)
                for (int ki = 0; ki < static_cast<int>(p->subpaths[si].knots.size()); ++ki) pathSel_.insert({static_cast<int>(si), ki});
            pathGrab_.part = 3;
            // Un tracé enregistré ou une forme a son propre nom d'étape ; le tracé de travail garde le sien (PhotoCraft #13290)
            const int edited = session_->editedPath();
            const bool work = edited >= 0 && session_->doc().paths[static_cast<size_t>(edited)].work;
            pathLabel_ = pathDuplicate_ ? tr("Dupliquer le tracé") : work ? tr("Déplacer le tracé") : tr("Faire glisser les tracés");
        } else if ((mods & Qt::AltModifier) && g.sub != penSub_ && (g.part == 4 || (g.part == 0 && tool == Tool::DirectSelection && !(mods & Qt::ControlModifier)))) {
            // Alt prend le sous-tracé entier. Depuis un segment, un glisser en déplace une copie, l'original reste ; depuis un point,
            // avec Maj ou sur le tracé d'un texte, le sous-tracé lui-même (PhotoCraft #13211)
            const img::Layer* l = session_->doc().activeLayer();
            const bool typed = session_->editedPath() == Session::kLayerPath && l && l->text;
            pathSel_.clear();
            for (int ki = 0; ki < static_cast<int>(knots.size()); ++ki) pathSel_.insert({g.sub, ki});
            pathBefore_ = pathSel_; // une copie abandonnée laisse le sous-tracé choisi
            pathDuplicate_ = g.part == 4 && !(mods & Qt::ShiftModifier) && !typed;
            pathGrab_.part = 3;
            pathLabel_ = pathDuplicate_ ? tr("Faire glisser le tracé") : tr("Faire glisser les points d'ancrage");
        } else if (g.part == 0) {
            // Le bout du tracé en cours est montré choisi, mais Ctrl + Maj n'ajoute qu'aux points pris ainsi (PhotoCraft #24011)
            if (penSub_ >= 0 && !std::exchange(penPicked_, true) && (mods & Qt::ShiftModifier)) pathSel_.clear();
            if (mods & Qt::ShiftModifier) {
                if (!pathSel_.erase({g.sub, g.knot})) pathSel_.insert({g.sub, g.knot});
            } else if (!pathSel_.count({g.sub, g.knot})) {
                pathSel_ = {{g.sub, g.knot}};
            }
            pathLabel_ = pathSel_.size() > 1 ? tr("Faire glisser les points d'ancrage") : tr("Faire glisser le point d'ancrage"); // (PhotoCraft #13205)
        } else if (g.part == 4) {
            // Un segment : ses deux points ; Suppr le retire seul (PhotoCraft delete_segment)
            const int n = static_cast<int>(knots.size());
            pathSel_ = {{g.sub, g.knot}, {g.sub, (g.knot + 1) % n}};
            if (picksSegments(tool)) pathSegment_ = std::pair{g.sub, g.knot};
            pathLabel_ = tr("Faire glisser le segment");
        } else {
            pathLabel_ = tr("Faire glisser le point de contrôle");
        }
        update();
        return;
    }

    if (tool == Tool::CurvaturePen && p && showTargetPath_) {
        const PathGrab g = pathHit(pos, false);
        // Un tracé en cours : ses points repris ne bougent pas, un appui sur l'un d'eux en ajoute un
        const bool carried = g.part == 0 && g.sub == penSub_ && g.knot < static_cast<int>(penKept_);
        if (g.part == 0 && !penClosesAt(pos) && !carried) {
            // Le déplacement d’un ancrage existant ne doit pas ajouter un point.
            pathGrab_ = g;
            pathSel_ = {{g.sub, g.knot}};
            pathLabel_ = tr("Faire glisser le point d'ancrage");
            pathLiveAsk_ = editingLiveShape();
            update();
            return;
        }
        // Sur la courbe en cours, un point s'insère à partir de trois points, sans Maj ni Alt ; pas dans un tracé repris
        if (g.part == 4 && (penSub_ < 0 || (g.sub == penSub_ && penKept_ == 0 && p->subpaths[static_cast<size_t>(g.sub)].knots.size() >= 3 &&
                                            !(mods & (Qt::ShiftModifier | Qt::AltModifier))))) {
            drag_ = Drag::None;
            if (!liveShapeEditAllowed(tr("Ajouter un point d'ancrage"))) return;
            p = currentPath();
            if (!p || g.sub >= static_cast<int>(p->subpaths.size())) return;
            dropLiveShape();
            auto& sp = p->subpaths[static_cast<size_t>(g.sub)];
            const auto idx = img::insertKnot(sp, static_cast<size_t>(g.knot), std::clamp(g.t, 0.01, 0.99));
            if (penSub_ >= 0) {
                sp.knots[idx].smooth = true;
                updateCurvature(sp);
            }
            pathGrab_ = {g.sub, static_cast<int>(idx), 0};
            pathSel_ = {{g.sub, pathGrab_.knot}};
            pathStart_ = *p;
            pathMoved_ = true;
            drag_ = Drag::PathEdit;
            pathLabel_ = tr("Ajouter un point d'ancrage");
            session_->pathEdited(pathLabel_, false);
            update();
            return;
        }
    }

    if (const PathGrab g = penHandleAt(pos, mods); g.part > 0) {
        pathGrab_ = g;
        pathLabel_ = tr("Faire glisser le point de contrôle");
        update();
        return;
    }
    if (penSub_ >= 0 && tool == Tool::Pen && p && !penClosesAt(pos)) {
        // Sur le dernier point : sa tangente de sortie s'efface, et un glisser la retire seule (PhotoCraft)
        img::Knot& k = p->subpaths[static_cast<size_t>(penSub_)].knots.back();
        if (QLineF(fromDoc({k.anchor.x, k.anchor.y}), pos).length() <= 5) {
            pathGrab_ = {penSub_, static_cast<int>(p->subpaths[static_cast<size_t>(penSub_)].knots.size()) - 1, 2};
            pathSel_ = {{penSub_, pathGrab_.knot}};
            pathRetract_ = true;
            pathLabel_ = tr("Reprendre le tracé");
            pathMoved_ = !(k.out == k.anchor) || k.smooth;
            k.out = k.anchor;
            k.smooth = false;
            if (pathMoved_) session_->pathEdited(pathLabel_, false);
            update();
            return;
        }
    }
    if (const PathGrab g = penEndAt(pos, mods); g.part == 0) {
        penResume(p->subpaths[static_cast<size_t>(g.sub)], g);
        pathSel_ = {{g.sub, static_cast<int>(p->subpaths[static_cast<size_t>(g.sub)].knots.size()) - 1}};
        drag_ = Drag::None;
        session_->pathEdited(tr("Reprendre le tracé"));
        update();
        return;
    }
    // Plume de courbure : le bout choisi d'un tracé ouvert, l'appui suivant le continue (PhotoCraft #10726)
    if (tool == Tool::CurvaturePen && penSub_ < 0 && !leftSel && pathSel_.size() == 1) {
        const auto [si, ki] = *pathSel_.begin();
        // Un bout du tracé de travail, un autre tracé choisi : l'appui en commence un nouveau dans celui-ci (PhotoCraft carry_on)
        const bool own = session_->chosenPath() == -1 || session_->editedPath() == session_->activePath();
        const img::Path* open = own ? penResumable() : nullptr;
        if (open && si < static_cast<int>(open->subpaths.size()) && !open->subpaths[static_cast<size_t>(si)].closed &&
            (ki == 0 || ki + 1 == static_cast<int>(open->subpaths[static_cast<size_t>(si)].knots.size())))
            penResume(p->subpaths[static_cast<size_t>(si)], {si, ki, 0});
    }

    if (picksSegments(tool) && pathLocked()) { // un outil de point ne voit pas une forme verrouillée
        if (tool == Tool::ConvertPoint && pathHit(pos, true).part >= 0 && pathHit(pos, true).part != 4) lockedPull_ = pos;
        drag_ = Drag::None;
        return;
    }
    // Alt donne la Conversion de point à la Plume, qui ne fait rien sur un segment (PhotoCraft #12742)
    if (tool == Tool::ConvertPoint || (tool == Tool::Pen && penSub_ < 0 && p && (mods & Qt::AltModifier) && pathHit(pos, true).part >= 0)) {
        const PathGrab g = pathHit(pos, true);
        if (g.part == 4 && tool == Tool::ConvertPoint) {
            // Un segment : Alt prend son sous-tracé, qu'un glisser copie (PhotoCraft #12742) ; sinon, sans Maj, un segment droit se
            // déplace seul quand rien n'est choisi, avec tout le tracé quand tous ses points le sont, et rien sinon (PhotoCraft #12741)
            const int n = static_cast<int>(p->subpaths[static_cast<size_t>(g.sub)].knots.size());
            const bool alt = mods & Qt::AltModifier;
            size_t all = 0;
            for (const img::Subpath& sub : p->subpaths) all += sub.knots.size();
            const bool none = segmentWas || pathSel_.empty(), whole = !alt && !none && pathSel_.size() == all;
            if (alt || (!(mods & Qt::ShiftModifier) && (none || whole) && straightSegment(*p, g.sub, g.knot))) {
                pathGrab_ = {g.sub, g.knot, alt ? 3 : 4};
                pathDuplicate_ = alt;
                pathLiveAsk_ = !alt && editingLiveShape();
                pathLabel_ = alt || whole ? tr("Faire glisser le tracé") : tr("Faire glisser le segment");
                if (alt) {
                    pathSel_.clear();
                    for (int ki = 0; ki < n; ++ki) pathSel_.insert({g.sub, ki});
                } else if (!whole) {
                    pathSel_ = {{g.sub, g.knot}, {g.sub, (g.knot + 1) % n}};
                    pathSegment_ = std::pair{g.sub, g.knot};
                }
                update();
                return;
            }
        }
        if (g.part < 0 || g.part == 4) {
            drag_ = Drag::None;
            if (g.part < 0 && !pathSel_.empty()) { // dans le vide : plus de point choisi, le tracé reste visé (PhotoCraft #33113)
                pathSel_.clear();
                update();
            }
            return;
        }
        pathGrab_ = g;
        pathSel_ = {{g.sub, g.knot}};
        img::Knot& k = p->subpaths[static_cast<size_t>(g.sub)].knots[static_cast<size_t>(g.knot)];
        if (g.part == 0) {
            // Clic : le point devient un sommet, un état d'historique s'il ne l'était pas ; glisser en tire des tangentes lisses
            pathMoved_ = k.smooth || !(k.in == k.anchor) || !(k.out == k.anchor);
            pathConverted_ = true;
            // Alt sur un sommet, avec l'outil : seule la tangente de sortie est tirée, celle d'entrée reste (PhotoCraft #12740)
            pathOutOnly_ = tool == Tool::ConvertPoint && (mods & Qt::AltModifier) && !k.smooth;
            pathIn_ = k.in;
            k.in = k.out = k.anchor;
            k.smooth = false;
            pathNewKnot_ = true;
            currentDoc_ = pressDoc_;
            pathGrab_.part = 2;
            // L'outil a ses propres noms d'étape ; Alt avec la Plume garde ceux du geste (PhotoCraft #12736)
            pathLabel_ = tool == Tool::ConvertPoint ? tr("Modifier le point d'ancrage") : tr("Convertir le point d'ancrage");
            session_->pathEdited(pathLabel_, false);
        } else {
            k.smooth = false; // une tangente tirée seule casse le point lisse
            pathLabel_ = tool == Tool::ConvertPoint ? tr("Faire glisser l'angle") : tr("Faire glisser le point de contrôle");
        }
        update();
        return;
    }

    if (tool == Tool::AddAnchorPoint || tool == Tool::DeleteAnchorPoint ||
        (tool == Tool::Pen && tools_->autoAddDelete && p && !(mods & Qt::AltModifier) && (penSub_ < 0 || !(mods & Qt::ShiftModifier)))) {
        PathGrab g = pathHit(pos, false);
        // Pendant le tracé, seul le sous-tracé en cours, hors de ses deux bouts : le premier le ferme, le dernier perd sa tangente
        const bool drawing = tool == Tool::Pen && penSub_ >= 0;
        if (drawing && (g.sub != penSub_ || (g.part == 0 && (g.knot == 0 || g.knot + 1 == static_cast<int>(p->subpaths[static_cast<size_t>(g.sub)].knots.size())))))
            g = {};
        const auto told = qScopeGuard([&, last = drawing ? p->subpaths[static_cast<size_t>(penSub_)].knots.size() : 0] {
            // Le tracé en cours se reprend à son dernier point ; un point retiré de sa partie reprise n'est plus à garder
            const img::Path* now = drawing && g.part >= 0 ? currentPath() : nullptr;
            if (!now) return;
            const size_t size = now->subpaths[static_cast<size_t>(penSub_)].knots.size();
            if (g.knot + (g.part == 4 ? 1 : 0) < static_cast<int>(penKept_)) penKept_ += size - last;
        });
        const bool alt = mods & Qt::AltModifier;
        if (tool == Tool::DeleteAnchorPoint) {
            const int edited = session_->editedPath();
            const bool saved = edited >= 0 && !session_->paths()[static_cast<size_t>(edited)].work;
            if (g.part >= 0 && edited == Session::kLayerPath && (g.part == 0 || alt)) drawnShape_ = session_->doc().activeLayer()->uid;
            if (g.part == 0 && !alt && undrawn) {
                pathSel_ = {{g.sub, g.knot}};
                drag_ = Drag::None;
                updateCursorShape();
                update();
                return;
            }
            if (g.part < 0 && (saved || edited == Session::kLayerPath)) { // dans le vide : les points se cachent, le tracé reste visé
                pathSel_.clear();
                if (saved) {
                    anchorsHidden_ = edited;
                    anchorsHiddenAt_ = -1;
                    anchorsHiddenTool_ = tool;
                } else drawnShape_ = 0;
                drag_ = Drag::None;
                updateCursorShape();
                update();
                return;
            }
        }
        if (alt && (tool == Tool::AddAnchorPoint ? g.part >= 0 : g.part == 0)) {
            // Alt : tout le sous-tracé, dont un glisser déplace une copie ; avec Maj, rien depuis un point (PhotoCraft #12709, #12770,
            // #33085, #33470)
            pathSel_.clear();
            for (int ki = 0; ki < static_cast<int>(p->subpaths[static_cast<size_t>(g.sub)].knots.size()); ++ki) pathSel_.insert({g.sub, ki});
            if (g.part == 0 && (mods & Qt::ShiftModifier)) drag_ = Drag::None;
            else {
                pathGrab_ = {g.sub, g.knot, 3};
                pathDuplicate_ = true;
                pathLabel_ = g.part == 0 ? tr("Dupliquer les tracés") : tr("Faire glisser le tracé");
            }
            update();
            return;
        }
        if (g.part == 0 && tool != Tool::AddAnchorPoint) {
            drag_ = Drag::None;
            if (!liveShapeEditAllowed(tr("Supprimer le point d'ancrage"))) return;
            p = currentPath();
            if (!p) return;
            dropLiveShape();
            if (lastMaskKnot(*p)) return;
            const size_t parts = p->subpaths.size();
            img::deleteKnot(p->subpaths[static_cast<size_t>(g.sub)], static_cast<size_t>(g.knot));
            img::dropEmptySubpaths(*p);
            pathSel_.clear();
            // Sur un tracé enregistré, le point suivant est choisi (PhotoCraft #12769)
            const int edited = session_->editedPath();
            if (tool == Tool::DeleteAnchorPoint && edited >= 0 && !session_->paths()[static_cast<size_t>(edited)].work && p->subpaths.size() == parts) {
                const img::Subpath& left = p->subpaths[static_cast<size_t>(g.sub)];
                const int count = static_cast<int>(left.knots.size());
                if (g.knot < count) pathSel_ = {{g.sub, g.knot}};
                else if (left.closed && count > 0) pathSel_ = {{g.sub, 0}};
            }
            session_->pathEdited(tr("Supprimer le point d'ancrage"));
            drag_ = Drag::None;
            update();
            return;
        }
        if (g.part == 4 && (tool != Tool::DeleteAnchorPoint || alt)) {
            const size_t k = img::insertKnot(p->subpaths[static_cast<size_t>(g.sub)], static_cast<size_t>(g.knot), g.t);
            pathGrab_ = {g.sub, static_cast<int>(k), 0};
            pathSel_ = {{g.sub, static_cast<int>(k)}};
            penPicked_ = false;
            pathLabel_ = tr("Ajouter un point d'ancrage");
            pathMoved_ = true;
            if (tool == Tool::AddAnchorPoint) { // un glisser tire les tangentes du nouveau point (PhotoCraft #12707)
                pathAdded_ = pathNewKnot_ = true;
                pathGrab_.part = 2;
                currentDoc_ = docPos;
            }
            session_->pathEdited(pathLabel_, false);
            update();
            return;
        }
        // Suppression de point d'ancrage : un segment droit se tire comme avec la Sélection directe, pas celui d'une forme dont la
        // position est verrouillée ni d'un tracé aux points tous choisis (PhotoCraft #12767)
        if (tool == Tool::DeleteAnchorPoint && g.part == 4 && !undrawn) {
            const size_t to = static_cast<size_t>(g.knot + 1) % p->subpaths[static_cast<size_t>(g.sub)].knots.size();
            const img::Layer* l = session_->doc().activeLayer();
            size_t all = 0;
            for (const img::Subpath& sub : p->subpaths) all += sub.knots.size();
            if (straightSegment(*p, g.sub, g.knot) && (segmentWas || pathSel_.size() < all) &&
                !(session_->editedPath() == Session::kLayerPath && l && l->positionLocked())) {
                pathGrab_ = g;
                pathLiveAsk_ = editingLiveShape();
                pathSel_ = {{g.sub, g.knot}, {g.sub, static_cast<int>(to)}};
                pathSegment_ = std::pair{g.sub, g.knot};
                pathLabel_ = tr("Faire glisser le segment");
                update();
                return;
            }
        }
        if (tool != Tool::Pen) {
            drag_ = Drag::None;
            return;
        }
    }

    if (tool == Tool::FreeformPen) {
        pathGrab_ = freeformEndAt(pos, mods);
        freeformTarget_ = session_->activePath();
        freeformLayer_ = session_->doc().activeOrNone();
        freeformShape_ = tools_->penShape;
        freeform_ = {at};
        drag_ = Drag::Freeform;
        updateCursorShape();
        return;
    }

    // Plume, Plume de courbure : un nouveau point, au pixel entier le plus proche (PhotoCraft pixel_grid)
    const bool curvature = tool == Tool::CurvaturePen;
    if (extras_.prefs.vectorsOnPixels) at = {std::round(at.x), std::round(at.y)};
    if (penSub_ >= 0 && p && penSub_ < static_cast<int>(p->subpaths.size()) && !p->subpaths[static_cast<size_t>(penSub_)].closed) {
        img::Subpath& s = p->subpaths[static_cast<size_t>(penSub_)];
        if (penClosesAt(pos)) { // sur le premier point
            s.closed = true;
            if (curvature) {
                updateCurvature(s, penKept_);
            } else {
                // Un clic ferme sur un sommet, sans tangente d'arrivée ; un glisser la tire du point tel qu'il était
                pathClosing_ = true;
                penFirst_ = s.knots.front();
                s.knots.front().in = s.knots.front().anchor;
                s.knots.front().smooth = false;
            }
            pathGrab_ = {penSub_, 0, 2};
            pathSel_ = {{penSub_, 0}};
            pathLabel_ = tr("Fermer le tracé");
            pathMoved_ = true; // la fermeture compte même sans glisser
            penEnd();
            session_->pathEdited(pathLabel_, false);
            update();
            return;
        }
        // Maj : sur l'axe ou la diagonale la plus proche, sans dépasser le petit écart du pointeur (PhotoCraft #12893)
        if (mods & Qt::ShiftModifier) at = penShifted(s.knots.back().anchor, at);
        if (extras_.prefs.vectorsOnPixels) at = {std::round(at.x), std::round(at.y)};
        s.knots.push_back(img::Knot::corner(at.x, at.y));
        if (curvature) {
            s.knots.back().smooth = !(mods & Qt::AltModifier);
            updateCurvature(s, penKept_);
        }
        pathGrab_ = {penSub_, static_cast<int>(s.knots.size()) - 1, curvature ? 0 : 2};
        pathLabel_ = tr("Nouveau point d'ancrage");
    } else if (penStartsShapeLayer()) {
        // Mode Forme : le premier point crée un calque de forme (fond et contour des outils de forme), dont la
        // forme est le tracé que la Plume dessine ; l'état d'historique est inscrit au lâcher
        img::Path seed;
        img::Subpath s;
        s.knots.push_back(img::Knot::corner(at.x, at.y));
        seed.subpaths.push_back(std::move(s));
        const QColor fill = tools_->shape.fill.isValid() ? tools_->shape.fill : tools_->foreground;
        session_->newShapeLayer(seed, session_->docColor(toToolColor(fill)), tr("Forme"), ToolState::shapeStroke(tools_->shape), {}, false, {}, tools_->shape.alignEdges, ToolState::shapeFill(tools_->shape));
        session_->aimLayerPath(); // la Plume dessine dedans, même si un tracé enregistré était choisi
        p = session_->pathAt(Session::kLayerPath);
        pathStart_ = img::Path{};
        penStart(0, 0);
        pathGrab_ = {0, 0, curvature ? 0 : 2};
        pathLabel_ = tr("Nouveau calque de forme");
    } else {
        const bool fresh = !session_->pathAt(tools_->penShape ? session_->activePath() : session_->chosenPath());
        const int index = session_->drawingPath(tools_->penShape);
        if (fresh) { // un nouveau tracé de travail ne sera choisi qu'à la fin du dessin (PhotoCraft start_live_path)
            session_->setActivePath(-1);
            session_->editPath(index, true);
        }
        p = session_->pathAt(index);
        pathStart_ = *p;
        img::Subpath s;
        s.op = tools_->pathOp;
        s.knots.push_back(img::Knot::corner(at.x, at.y));
        p->subpaths.push_back(std::move(s));
        penStart(static_cast<int>(p->subpaths.size()) - 1, 0);
        pathGrab_ = {penSub_, 0, curvature ? 0 : 2};
        pathLabel_ = fresh ? tr("Nouveau tracé de travail") : tr("Nouveau point d'ancrage");
    }
    if (curvature && p) {
        if (pathGrab_.knot == 0) p->subpaths[static_cast<size_t>(penSub_)].knots.front().smooth = !(mods & Qt::AltModifier);
        pathStart_ = *p;
    }
    pathNewKnot_ = !curvature;
    pathMoved_ = true; // un point posé compte même sans glisser
    pathSel_ = {{pathGrab_.sub, pathGrab_.knot}};
    penPicked_ = false;
    session_->pathEdited(pathLabel_, false);
    update();
}

// Sélection de tracé : la course d'un glisser, en pixels entiers (PhotoCraft path_selection_end et snapped_outline).
// Maj pressée pendant le glisser d'un composant déjà choisi verrouille l'axe, ou la diagonale au petit côté (#13285).
// Le contour entier d'un tracé enregistré ou d'une forme dynamique seule s'aimante (#19817), pas aux calques verrouillés (#20769).
// Une forme entière dont le calque aligne ses bords arrive sur des pixels entiers, à gauche et en haut ; sous Maj, l'axe
// verrouillé ne bouge pas et une diagonale garde sa course (#13279).
QPointF CanvasWidget::pathSelectionDelta(QPointF d, Qt::KeyboardModifiers mods) const
{
    if ((mods & Qt::ShiftModifier) && !(pressMods_ & Qt::ShiftModifier) && pathOnSelected_) {
        const double x = std::abs(d.x()), y = std::abs(d.y()), lo = std::min(x, y);
        if (std::max(x, y) < 2 * lo) d = {std::copysign(lo, d.x()), std::copysign(lo, d.y())};
        else if (x >= y) d.setY(0);
        else d.setX(0);
        d = {std::round(d.x()), std::round(d.y())};
        return d.x() != 0 && d.y() != 0 ? d : alignedPathDelta(d, true);
    }
    const int active = session_->editedPath();
    bool whole = extras_.snap && !(mods & Qt::ControlModifier) && !pathSel_.empty();
    size_t knots = 0;
    for (const img::Subpath& sub : pathStart_.subpaths) knots += sub.knots.size();
    whole = whole && knots == pathSel_.size();
    if (active == Session::kLayerPath) {
        const img::Layer* l = session_->doc().activeLayer();
        // La forme était dynamique à l'appui : pendant le glissement, son contour n'est plus celui du repère
        const img::LiveShape* live = l && l->shape && l->vmask && l->vmask->live && l->vmask->liveStamp == pathStart_ ? &*l->vmask->live : nullptr;
        whole = whole && live && live->kind != img::LiveShape::Kind::Line && !l->alignEdges && !l->positionLocked() && !l->pixelsLocked() &&
                session_->doc().selectedLayers().size() <= 1;
    } else {
        const auto& paths = session_->doc().paths;
        whole = whole && active >= 0 && active < static_cast<int>(paths.size()) && !paths[static_cast<size_t>(active)].work;
    }
    if (whole) {
        double b[4] = {1e300, 1e300, -1e300, -1e300};
        for (const img::Subpath& sub : pathStart_.subpaths) {
            const auto [x0, y0, x1, y1] = img::subpathBounds(sub);
            b[0] = std::min(b[0], x0), b[1] = std::min(b[1], y0), b[2] = std::max(b[2], x1), b[3] = std::max(b[3], y1);
        }
        for (const bool vertical : {true, false}) {
            const double lo = (vertical ? b[0] + d.x() : b[1] + d.y()), len = vertical ? b[2] - b[0] : b[3] - b[1];
            std::optional<double> best;
            for (const double edge : {lo, lo + len / 2, lo + len})
                if (const auto t = snapValue(edge, vertical, SnapAll); t && (!best || std::abs(*t - edge) < std::abs(*best))) best = *t - edge;
            if (best) (vertical ? d.rx() : d.ry()) += *best;
        }
    }
    return alignedPathDelta({std::round(d.x()), std::round(d.y())}, false);
}

QPointF CanvasWidget::alignedPathDelta(QPointF d, bool locked) const
{
    const img::Layer* l = session_->doc().activeLayer();
    if (tools_->tool != Tool::PathSelection || session_->editedPath() != Session::kLayerPath || !l || !l->shape || !l->alignEdges) return d;
    size_t knots = 0;
    double left = 1e300, top = 1e300;
    for (const img::Subpath& sub : pathStart_.subpaths) {
        knots += sub.knots.size();
        if (sub.knots.empty()) continue;
        const auto b = img::subpathBounds(sub);
        left = std::min(left, b[0]), top = std::min(top, b[1]);
    }
    if (knots == 0 || knots != pathSel_.size()) return d; // des composants seulement
    const auto land = [locked](double edge, double by) { return locked && by == 0 ? by : std::round(edge + by) - edge; };
    return {land(left, d.x()), land(top, d.y())};
}

void CanvasWidget::pathDrag(QPointF docPos, Qt::KeyboardModifiers mods)
{
    if (drag_ == Drag::Freeform) {
        const img::PathPoint point{docPos.x(), docPos.y()};
        if (freeform_.empty() || freeform_.back() != point) {
            freeform_.push_back(point);
            emit penDraftChanged();
        }
        update();
        return;
    }
    img::Path* p = currentPath();
    if (!p || pathGrab_.sub < 0 || pathGrab_.sub >= static_cast<int>(p->subpaths.size())) return;
    if (pathGrab_.knot < 0 || pathGrab_.knot >= static_cast<int>(p->subpaths[static_cast<size_t>(pathGrab_.sub)].knots.size())) return;
    if (const bool pulls = pathNewKnot_ && tools_->tool == Tool::ConvertPoint; pathAdded_ || pulls) {
        // Barre d'espace : le point posé, ou celui dont la Conversion de point tire les tangentes, suit le pointeur avec
        // elles (PhotoCraft #33082)
        const QPointF step = docPos - std::exchange(currentDoc_, docPos);
        if (spaceDown_ && !step.isNull() && (!pulls || pathPulled_)) {
            pathIn_.x += step.x(), pathIn_.y += step.y();
            img::Knot& knot = p->subpaths[static_cast<size_t>(pathGrab_.sub)].knots[static_cast<size_t>(pathGrab_.knot)];
            for (img::PathPoint* q : {&knot.anchor, &knot.in, &knot.out}) q->x += step.x(), q->y += step.y();
            pressDoc_ += step;
            session_->pathEdited(pathLabel_, false);
            update();
        }
    }
    QPointF delta = docPos - pressDoc_;
    const double travel = QLineF(fromDoc(pressDoc_), fromDoc(docPos)).length();
    if (travel < 2 && (!pathMoved_ || (pathConverted_ && !pathPulled_))) return;
    if ((pathRetract_ || pathClosing_ || pathAdded_) && !pathPulled_ && travel < 3) return; // un clic, malgré un léger tremblement
    if (!pathMoved_ && pathRefused()) {
        drag_ = Drag::None;
        return;
    }
    pathPulled_ = pathRetract_ || pathClosing_ || pathAdded_ || pathConverted_;
    pathMoved_ = true;
    if (pathDuplicate_) {
        // Les sous-tracés choisis restent ; leurs copies, en dernier, deviennent le choix et se déplacent (PhotoCraft)
        pathDuplicate_ = false;
        pathCopied_ = true;
        std::set<int> subs;
        for (const auto& [si, ki] : pathSel_)
            if (si < static_cast<int>(p->subpaths.size())) subs.insert(si);
        if (tools_->tool == Tool::ConvertPoint) pathBefore_ = pathSel_; // elle garde le sous-tracé si la copie est abandonnée
        pathSel_.clear();
        const std::vector<size_t> sources(subs.begin(), subs.end()), copies = img::duplicateSubpaths(*p, sources);
        const int grabbed = pathGrab_.sub;
        for (size_t n = 0; n < copies.size(); ++n) {
            const int at = static_cast<int>(copies[n]);
            for (int ki = 0; ki < static_cast<int>(p->subpaths[copies[n]].knots.size()); ++ki) pathSel_.insert({at, ki});
            if (static_cast<int>(sources[n]) == grabbed) pathGrab_.sub = at;
        }
        pathStart_ = *p;
    }
    if (pathGrab_.part == 3) {
        pathShift_ = delta = pathSelectionDelta(delta, mods);
        pathStill_ = !pathCopied_ && delta.isNull(); // revenu à son départ : aucun état d'historique
    } else if (pathGrab_.part == 4 && (mods & Qt::ShiftModifier)) {
        // Maj, même enfoncée en route : un segment reste sur l'axe, ou sur la diagonale près d'elle (PhotoCraft #33465)
        const double x = std::abs(delta.x()), y = std::abs(delta.y()), lo = std::min(x, y);
        if (std::max(x, y) < 2 * lo) delta = {std::copysign(lo, delta.x()), std::copysign(lo, delta.y())};
        else if (x >= y) delta.setY(0);
        else delta.setX(0);
    }
    img::Subpath& s = p->subpaths[static_cast<size_t>(pathGrab_.sub)];
    img::Knot& k = s.knots[static_cast<size_t>(pathGrab_.knot)];
    img::PathPoint at{docPos.x(), docPos.y()};
    const auto constrain = [&](img::PathPoint origin, img::PathPoint q) {
        if (!(mods & Qt::ShiftModifier)) return q;
        const double dx = q.x - origin.x, dy = q.y - origin.y, len = std::hypot(dx, dy);
        const double a = std::round(std::atan2(dy, dx) / (M_PI / 4)) * (M_PI / 4);
        return img::PathPoint{origin.x + len * std::cos(a), origin.y + len * std::sin(a)};
    };
    // Un point du tracé se pose sur les repères et la grille, pas sur les calques ni les bords du document (PhotoCraft #19821) ;
    // de même le bout d'une tangente avec l'outil Conversion de point (PhotoCraft #33382)
    const auto toGuides = [&](img::PathPoint q) {
        if (mods & Qt::ControlModifier) return q;
        const auto x = snapValue(q.x, true, SnapGuides | SnapGrid, {{q.y, q.y}}), y = snapValue(q.y, false, SnapGuides | SnapGrid, {{q.x, q.x}});
        return img::PathPoint{x.value_or(q.x), y.value_or(q.y)};
    };
    // Maj, les tangentes tirées d'un point avec l'outil Conversion de point (PhotoCraft #12739)
    const auto pulled = [&](img::PathPoint origin, img::PathPoint q) {
        if (tools_->tool != Tool::ConvertPoint) return constrain(origin, q);
        return mods & Qt::ShiftModifier ? img::lockPulledHandle(origin, q) : toGuides(q);
    };
    if (pathClosing_) {
        // La fermeture : la tangente d'arrivée à l'opposé du pointeur ; la sortie ne tourne que sur un point lisse, et Alt la fige
        const img::PathPoint to = constrain(k.anchor, at), a = k.anchor;
        k.in = {2 * a.x - to.x, 2 * a.y - to.y};
        const double dx = a.x - k.in.x, dy = a.y - k.in.y, len = std::hypot(dx, dy);
        k.smooth = penFirst_.smooth && !(mods & Qt::AltModifier);
        if (k.smooth && len > 0) {
            const double reach = std::hypot(penFirst_.out.x - a.x, penFirst_.out.y - a.y);
            k.out = {a.x + dx / len * reach, a.y + dy / len * reach};
        }
    } else if (pathRetract_) {
        pathLabel_ = tr("Faire glisser le point de contrôle");
        k.out = constrain(k.anchor, at);
    } else if (pathOutOnly_) {
        k.out = pulled(k.anchor, at);
        k.in = pathIn_;
        k.smooth = false;
    } else if (pathNewKnot_) {
        // Le point posé : on en tire la tangente de sortie, l'entrée suit à l'opposé (Alt : elle reste)
        k.out = !pathAdded_ ? pulled(k.anchor, at) : mods & Qt::ShiftModifier ? penShifted(k.anchor, at) : at;
        if (!(mods & Qt::AltModifier)) k.in = {2 * k.anchor.x - k.out.x, 2 * k.anchor.y - k.out.y};
        k.smooth = !(mods & Qt::AltModifier);
    } else if (pathGrab_.part == 1 || pathGrab_.part == 2) {
        const img::Subpath& before = pathStart_.subpaths[static_cast<size_t>(pathGrab_.sub)];
        const img::Knot& was = before.knots[static_cast<size_t>(pathGrab_.knot)];
        img::PathPoint& moved = pathGrab_.part == 1 ? k.in : k.out;
        img::PathPoint& other = pathGrab_.part == 1 ? k.out : k.in;
        const img::PathPoint start = pathGrab_.part == 1 ? was.in : was.out;
        moved = {start.x + delta.x(), start.y + delta.y()};
        // Maj, la tangente seule : la bande de 45° la plus proche, en gardant le x du pointeur (PhotoCraft)
        if ((mods & Qt::AltModifier) || tools_->tool == Tool::ConvertPoint) {
            if (mods & Qt::ShiftModifier) moved = img::lockHandle(k.anchor, moved);
            else if (tools_->tool == Tool::ConvertPoint) moved = toGuides(moved);
        } else {
            moved = constrain(k.anchor, moved);
        }
        if (mods & Qt::AltModifier) k.smooth = false;
        // Un point lisse garde ses tangentes alignées ; l'autre garde sa longueur
        if (k.smooth) {
            const img::PathPoint otherWas = pathGrab_.part == 1 ? was.out : was.in;
            const double l = std::hypot(otherWas.x - k.anchor.x, otherWas.y - k.anchor.y), dx = moved.x - k.anchor.x, dy = moved.y - k.anchor.y;
            const double ml = std::hypot(dx, dy);
            if (ml > 1e-9) other = {k.anchor.x - dx / ml * l, k.anchor.y - dy / ml * l};
        }
    } else if (pathGrab_.part == 4 && !straightSegment(pathStart_, pathGrab_.sub, pathGrab_.knot)) {
        // Un segment courbe se plie, ses ancrages restent ; « Contraindre » ne vaut que sans touche (PhotoCraft #13214)
        constexpr auto keys = Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier;
        s = pathStart_.subpaths[static_cast<size_t>(pathGrab_.sub)];
        img::dragSegment(s, static_cast<size_t>(pathGrab_.knot), pathGrab_.t, delta.x(), delta.y(),
                         tools_->tool == Tool::DirectSelection && tools_->constrainPathDragging && !((mods | pressMods_) & keys));
    } else {
        // Maj, à l'appui ou en route : la course des ancrages reste sur le multiple de 45° le plus proche (PhotoCraft #5475)
        const bool locked = pathGrab_.part == 0 && tools_->tool != Tool::CurvaturePen && (mods & Qt::ShiftModifier);
        if (locked && !delta.isNull()) {
            const double a = std::round(std::atan2(delta.y(), delta.x()) / (M_PI / 4)) * (M_PI / 4);
            const QPointF along(std::cos(a), std::sin(a));
            delta = along * QPointF::dotProduct(delta, along);
        }
        if (pathGrab_.part == 0 && !locked && tools_->tool == Tool::DirectSelection && !(mods & Qt::ControlModifier) &&
            pathGrab_.sub < static_cast<int>(pathStart_.subpaths.size()) &&
            pathGrab_.knot < static_cast<int>(pathStart_.subpaths[static_cast<size_t>(pathGrab_.sub)].knots.size())) {
            const img::PathPoint from = pathStart_.subpaths[static_cast<size_t>(pathGrab_.sub)].knots[static_cast<size_t>(pathGrab_.knot)].anchor;
            const img::PathPoint to = toGuides({from.x + delta.x(), from.y + delta.y()});
            delta = {to.x - from.x, to.y - from.y};
        }
        // Ancrages choisis, segment ou sous-tracés : tout ce qui est choisi se déplace
        for (const auto& [si, ki] : pathSel_) {
            if (si >= static_cast<int>(p->subpaths.size()) || si >= static_cast<int>(pathStart_.subpaths.size())) continue;
            auto& knots = p->subpaths[static_cast<size_t>(si)].knots;
            const auto& start = pathStart_.subpaths[static_cast<size_t>(si)].knots;
            if (ki >= static_cast<int>(knots.size()) || ki >= static_cast<int>(start.size())) continue;
            const img::Knot& w = start[static_cast<size_t>(ki)];
            img::Knot& m = knots[static_cast<size_t>(ki)];
            const auto shift = [&](img::PathPoint q) { return img::PathPoint{q.x + delta.x(), q.y + delta.y()}; };
            m.anchor = shift(w.anchor);
            m.in = shift(w.in);
            m.out = shift(w.out);
        }
        if (extras_.smartGuides && (selectingComponents() || tools_->tool == Tool::DirectSelection))
            pathAlignmentGuides(*p, true);
        if (tools_->tool == Tool::CurvaturePen && pathGrab_.part == 0 && !(pressMods_ & Qt::ControlModifier))
            updateCurvature(s, pathGrab_.sub == penSub_ ? penKept_ : 0);
    }
    session_->pathEdited(pathLabel_, false);
    update();
}

bool CanvasWidget::penClosesAt(QPointF pos) const
{
    const img::Path* p = currentPath();
    if (!p || penSub_ < 0 || penSub_ >= static_cast<int>(p->subpaths.size())) return false;
    const img::Subpath& s = p->subpaths[static_cast<size_t>(penSub_)];
    const size_t least = tools_->tool == Tool::CurvaturePen && penKept_ > 0 ? 3 : 2; // une courbe reprise demande trois points
    return !s.closed && s.knots.size() >= least && QLineF(fromDoc(QPointF(s.knots[0].anchor.x, s.knots[0].anchor.y)), pos).length() <= 6;
}

// Rien en cours, le tracé dont une plume peut reprendre un sous-tracé ouvert : en mode Forme celui du calque de forme actif, en
// mode Tracé celui du tracé affiché (PhotoCraft #6593)
const img::Path* CanvasWidget::penResumable() const
{
    if (penSub_ >= 0 || !showTargetPath_) return nullptr;
    const img::Path* p = currentPath();
    const img::Layer* l = session_->doc().activeLayer();
    const bool shape = session_->editedPath() == Session::kLayerPath && l && l->shape;
    if (!p || shape != tools_->penShape || (shape && (l->pixelsLocked() || l->positionLocked()))) return nullptr;
    return p;
}

// Reprend un sous-tracé par l'un de ses bouts ; par le début, il change de sens
void CanvasWidget::penResume(img::Subpath& s, PathGrab g)
{
    // Le tracé de travail non choisi ne le sera qu'à la fin du dessin (PhotoCraft resume, commit_path_current)
    if (const int edited = session_->editedPath(); edited != session_->activePath()) session_->editPath(edited, true);
    if (g.knot == 0 && s.knots.size() > 1) {
        std::reverse(s.knots.begin(), s.knots.end());
        for (img::Knot& k : s.knots) std::swap(k.in, k.out);
    }
    penStart(g.sub, s.knots.size());
}

// L'extrémité qu'un appui de la Plume reprendrait, la dernière d'abord. Alt est à la Conversion de point ; la Plume de
// courbure, elle, choisit ou déplace le point
CanvasWidget::PathGrab CanvasWidget::penEndAt(QPointF pos, Qt::KeyboardModifiers mods) const
{
    if (tools_->tool != Tool::Pen || (mods & (Qt::AltModifier | Qt::ControlModifier))) return {};
    const img::Path* p = penResumable();
    if (!p) return {};
    // Le bout le plus proche de tous les sous-tracés, pas le premier à portée (PhotoCraft #9396)
    PathGrab best;
    double reach = 5;
    for (int si = 0; si < static_cast<int>(p->subpaths.size()); ++si) {
        const img::Subpath& s = p->subpaths[static_cast<size_t>(si)];
        if (s.closed) continue;
        for (const int ki : {static_cast<int>(s.knots.size()) - 1, 0}) {
            if (ki < 0) continue;
            const img::PathPoint at = s.knots[static_cast<size_t>(ki)].anchor;
            const double d = QLineF(fromDoc({at.x, at.y}), pos).length();
            if (d <= reach && (best.part < 0 || d < reach)) best = {si, ki, 0}, reach = d;
        }
    }
    return best;
}

// La Plume montre, du tracé en cours, les tangentes du dernier point et la sortie du précédent, qui forme le dernier segment
std::vector<CanvasWidget::PathGrab> CanvasWidget::penHandles() const
{
    const img::Path* p = currentPath();
    if (tools_->tool != Tool::Pen || !p || penSub_ < 0 || penSub_ >= static_cast<int>(p->subpaths.size())) return {};
    const auto& knots = p->subpaths[static_cast<size_t>(penSub_)].knots;
    const int n = static_cast<int>(knots.size());
    std::vector<PathGrab> shown;
    if (n > 0 && !(knots.back().in == knots.back().anchor)) shown.push_back({penSub_, n - 1, 1});
    if (n > 0 && !(knots.back().out == knots.back().anchor)) shown.push_back({penSub_, n - 1, 2});
    if (n > 1 && !(knots[static_cast<size_t>(n - 2)].out == knots[static_cast<size_t>(n - 2)].anchor)) shown.push_back({penSub_, n - 2, 2});
    return shown;
}

// Alt sur l'une de ces tangentes la saisit seule (PhotoCraft, grabbed_handle)
CanvasWidget::PathGrab CanvasWidget::penHandleAt(QPointF pos, Qt::KeyboardModifiers mods) const
{
    if (!(mods & Qt::AltModifier) || (mods & Qt::ControlModifier)) return {};
    PathGrab best;
    double reach = 5;
    for (const PathGrab& g : penHandles()) {
        const img::Knot& k = currentPath()->subpaths[static_cast<size_t>(g.sub)].knots[static_cast<size_t>(g.knot)];
        const img::PathPoint q = g.part == 1 ? k.in : k.out;
        const double d = QLineF(fromDoc({q.x, q.y}), pos).length();
        if (d <= reach && (best.part < 0 || d < reach)) best = g, reach = d;
    }
    return best;
}

// En mode Tracé, chacun des deux bouts d'un sous-tracé ouvert du tracé de travail affiché peut être repris. Un bout
// sélectionné, lui ou le segment qu'il termine, passe devant un plus proche ; seul lui change le pointeur (part 0)
// (PhotoCraft #12836, #33227). En mode Forme avec « Nouveau calque », ceux de la forme choisie, si elle n'est pas verrouillée ;
// avec une autre opération, le trait la rejoint à part (#33954).
CanvasWidget::PathGrab CanvasWidget::freeformEndAt(QPointF pos, Qt::KeyboardModifiers mods) const
{
    const int active = session_->activePath();
    if (tools_->penMagnetic || !showTargetPath_ || (mods & (Qt::AltModifier | Qt::ControlModifier))) return {};
    const img::Path* path = nullptr;
    if (tools_->penShape) {
        const img::Layer* l = session_->doc().activeLayer();
        if (active != Session::kLayerPath || !l || !l->shape || !l->vmask || !tools_->shape.newLayer || l->pixelsLocked() || l->positionLocked()) return {};
        path = &l->vmask->path;
    } else {
        if (active < 0 || active >= static_cast<int>(session_->paths().size()) || !session_->paths()[static_cast<size_t>(active)].work) return {};
        path = &session_->paths()[static_cast<size_t>(active)].path;
    }
    const auto segment = selectedSegment();
    PathGrab hit;
    double best = 5;
    for (int i = 0; i < static_cast<int>(path->subpaths.size()); ++i) {
        const auto& sp = path->subpaths[static_cast<size_t>(i)];
        if (sp.closed || sp.knots.size() < 2) continue;
        const int last = static_cast<int>(sp.knots.size()) - 1;
        for (const int k : {last, 0}) {
            const auto anchor = sp.knots[static_cast<size_t>(k)].anchor;
            const double d = QLineF(pos, fromDoc({anchor.x, anchor.y})).length();
            const int part = pathSel_.contains({i, k}) || segment.contains({i, k}) ? 0 : -1;
            if (d > 5 || (hit.sub >= 0 && (part < hit.part || (part == hit.part && d >= best)))) continue;
            hit = {i, k, part};
            best = d;
        }
    }
    return hit;
}

void CanvasWidget::finishMagneticPen(bool closed, bool straight)
{
    if (!magnetic_) return;
    // Le lasso referme implicitement le dernier segment droit. Entrée termine au dernier point.
    auto points = magnetic_->close(!closed || straight, magneticSettings());
    auto anchors = magnetic_->anchors();
    cancelPolygon();
    if (points.size() < 2) return;
    if (closed && !straight && points.back() != points.front()) points.push_back(points.front());
    if (anchors.back() < points.size() - 1) anchors.push_back(points.size() - 1);

    // Ajuster séparément les portions entre ancrages pour conserver les points fixés par le geste.
    img::Subpath result;
    result.closed = closed;
    std::vector<img::PathPoint> segment;
    for (size_t i = 1; i < anchors.size(); ++i) {
        segment.clear();
        for (size_t j = anchors[i - 1]; j <= anchors[i]; ++j) segment.push_back({points[j].first, points[j].second});
        auto fit = img::fitFreehand(segment, tools_->curveFit, false);
        if (fit.knots.empty()) continue;
        if (result.knots.empty()) result.knots.push_back(fit.knots.front());
        else result.knots.back().out = fit.knots.front().out;
        result.knots.insert(result.knots.end(), fit.knots.begin() + 1, fit.knots.end());
    }
    if (closed && result.knots.size() >= 2 && result.knots.front().anchor == result.knots.back().anchor) {
        result.knots.front().in = result.knots.back().in;
        result.knots.pop_back();
    }
    if (result.knots.size() >= 2) commitFreeform(std::move(result));
}

void CanvasWidget::commitFreeform(img::Subpath s)
{
    if (!s.knots.empty() && penStartsShapeLayer()) {
        // Mode Forme : un calque de forme d'après le tracé dessiné
        img::Path shape;
        shape.subpaths.push_back(std::move(s));
        const QColor fill = tools_->shape.fill.isValid() ? tools_->shape.fill : tools_->foreground;
        session_->newShapeLayer(shape, session_->docColor(toToolColor(fill)), tr("Forme"), ToolState::shapeStroke(tools_->shape), {}, true, {}, tools_->shape.alignEdges, ToolState::shapeFill(tools_->shape));
        session_->setActivePath(Session::kLayerPath); // dessinée par une plume, elle est choisie (PhotoCraft commit_path_named)
    } else if (!s.knots.empty()) {
        const bool fresh = !session_->pathAt(tools_->penShape ? session_->activePath() : session_->chosenPath());
        img::Path* p = session_->pathAt(session_->drawingPath(tools_->penShape));
        s.op = tools_->pathOp;
        p->subpaths.push_back(std::move(s));
        session_->pathEdited(fresh ? tr("Nouveau tracé de travail") : tr("Plume libre"));
        freeformAt_ = session_->history().index();
        if (tools_->penShape) session_->setActivePath(Session::kLayerPath);
    }
}

// Alt relie des portions ajustées indépendamment. Les deux poignées qui bordent
// un segment droit restent sur leur ancre, y compris à la fermeture.
static img::Subpath fitFreeform(const std::vector<img::PathPoint>& points, const std::vector<size_t>& straight, double tolerance, bool closed)
{
    if (straight.empty()) return img::fitFreehand(points, tolerance, closed);
    img::Subpath result;
    auto& knots = result.knots;
    size_t start = 0;
    for (size_t i = 0; i <= straight.size(); ++i) {
        const size_t end = i < straight.size() ? straight[i] : points.size();
        const auto first = points.begin() + static_cast<std::ptrdiff_t>(start);
        const auto last = points.begin() + static_cast<std::ptrdiff_t>(end);
        auto part = img::fitFreehand({first, last}, tolerance, false);
        if (part.knots.empty()) knots.push_back(img::Knot::corner(first->x, first->y));
        else knots.insert(knots.end(), part.knots.begin(), part.knots.end());
        start = end;
    }
    if (closed && knots.size() > 3) {
        result.closed = true;
        const auto last = knots.back();
        knots.pop_back();
        auto& first = knots.front();
        first.in = {first.anchor.x + last.in.x - last.anchor.x, first.anchor.y + last.in.y - last.anchor.y};
        first.smooth = false;
    }
    return result;
}

void CanvasWidget::cancelFreeform()
{
    if (freeform_.empty()) return;
    if (drag_ == Drag::Freeform) drag_ = Drag::None;
    freeform_.clear();
    freeformStraights_.clear();
    emit penDraftChanged();
    update();
}

// La taille, le long de ses courbes, de la forme qu'une plume dessine : celle que les champs L et H montrent (PhotoCraft #12907)
std::optional<QSizeF> CanvasWidget::penDraftSize() const
{
    img::Path drawn;
    if (!freeform_.empty()) {
        img::Subpath& s = drawn.subpaths.emplace_back();
        for (const img::PathPoint& p : freeform_) s.knots.push_back({p, p, p});
    } else if (const img::Path* p = penSub_ >= 0 && tools_->penShape ? currentPath() : nullptr; p && penSub_ < static_cast<int>(p->subpaths.size())) {
        drawn.subpaths.push_back(p->subpaths[static_cast<size_t>(penSub_)]);
    } else return std::nullopt;
    const auto b = drawn.curveBounds();
    return b ? QSizeF((*b)[2] - (*b)[0], (*b)[3] - (*b)[1]) : QSizeF(0, 0);
}

void CanvasWidget::retractFreeform()
{
    if (freeformStraights_.empty()) {
        cancelFreeform();
        return;
    }
    freeform_.resize(freeformStraights_.back());
    freeformStraights_.pop_back();
    update();
}

void CanvasWidget::finishFreeform()
{
    drag_ = Drag::None;
    const auto points = std::exchange(freeform_, {});
    const auto straight = std::exchange(freeformStraights_, {});
    emit penDraftChanged();
    update();
    if (points.size() < 2) return;
    // Le seuil de fermeture est un carré de 3 px écran par axe (PhotoCraft #12830).
    const double scale = std::max(zoom_, 0.01);
    const auto nearEnd = [&](img::PathPoint a) {
        const auto b = points.back();
        return std::abs(a.x - b.x) * scale <= 3.000001 && std::abs(a.y - b.y) * scale <= 3.000001;
    };
    double length = 0;
    for (size_t i = 1; i < points.size(); ++i)
        length += std::hypot(points[i].x - points[i - 1].x, points[i].y - points[i - 1].y);
    const bool closed = length * scale > 24 && nearEnd(points.front());
    auto stroke = fitFreeform(points, straight, tools_->curveFit, closed);
    auto* path = currentPath();
    // Revenu à son départ, même sans se fermer, ou arrivé à l'autre bout, le trait reste un sous-tracé à part
    const bool fromFirst = pathGrab_.sub >= 0 && pathGrab_.knot == 0;
    if (pathGrab_.sub >= 0 && path && *path == pathStart_ && !nearEnd(points.front()) && stroke.knots.size() >= 2 &&
        !nearEnd((fromFirst ? path->subpaths[static_cast<size_t>(pathGrab_.sub)].knots.back() : path->subpaths[static_cast<size_t>(pathGrab_.sub)].knots.front()).anchor)) {
        auto& knots = path->subpaths[static_cast<size_t>(pathGrab_.sub)].knots;
        if (fromFirst) { // le sous-tracé est retourné, et ses points choisis le suivent
            const int last = static_cast<int>(knots.size()) - 1;
            std::ranges::reverse(knots);
            for (img::Knot& k : knots) std::swap(k.in, k.out);
            std::set<std::pair<int, int>> chosen;
            for (const auto& [sub, k] : pathSel_) chosen.insert({sub, sub == pathGrab_.sub ? last - k : k});
            pathSel_ = std::move(chosen);
            if (pathSegment_ && pathSegment_->first == pathGrab_.sub) pathSegment_->second = last - 1 - pathSegment_->second;
        }
        knots.back().out = knots.back().anchor;
        knots.back().smooth = false;
        knots.insert(knots.end(), stroke.knots.begin() + 1, stroke.knots.end());
        session_->pathEdited(tr("Plume libre"));
        freeformAt_ = session_->history().index();
    } else commitFreeform(std::move(stroke));
}

void CanvasWidget::pathRelease()
{
    if (drag_ == Drag::Freeform) {
        drag_ = Drag::None;
        if (mods_ & Qt::AltModifier) {
            currentDoc_ = {freeform_.back().x, freeform_.back().y};
            update();
        } else finishFreeform();
        return;
    }
    drag_ = Drag::None;
    pathNewKnot_ = pathOutOnly_ = pathAdded_ = false;
    if (pathMoved_ && !pathLabel_.isEmpty() && pathLiveAsk_ && !(pathGrab_.part == 3 && pathShift_.isNull())) { // revenu à son départ, rien à demander
        // Sélection directe sur une forme dynamique : Non remet le tracé d'avant le glisser
        pathLiveAsk_ = false;
        if (liveShapeEditAllowed(tr("Sélection directe"))) {
            dropLiveShape();
        } else if (img::Path* p = currentPath()) {
            *p = pathStart_;
            if (pathCopied_) { // les copies aussi s'en vont : le choix revient au sous-tracé d'origine (PhotoCraft #13216)
                dropCopies(*p, pathSel_);
                pathSel_ = pathBefore_;
                pathCopied_ = false;
            }
            session_->pathEdited(pathLabel_, false);
            pathMoved_ = false;
        }
    }
    // Une copie ramenée à son départ n'est pas gardée ; les points choisis avant l'appui le restent, ou le sous-tracé avec
    // la Conversion de point (PhotoCraft #12742, #33085). La Sélection de tracé, elle, la laisse sur place
    if (img::Path* p = currentPath(); p && pathMoved_ && pathCopied_ && pathGrab_.part == 3 && pathShift_.isNull() && tools_->tool != Tool::PathSelection) {
        dropCopies(*p, pathSel_);
        pathSel_ = pathBefore_;
        pathStill_ = true;
        session_->pathEdited(pathLabel_, false);
    }
    pathCopied_ = false;
    if (pathMoved_ && !pathStill_ && !pathLabel_.isEmpty()) session_->pathEdited(pathLabel_);
    pathMoved_ = pathStill_ = false;
    if (std::exchange(pathLent_, false)) { // l'outil de forme ne garde pas de composant choisi
        pathSel_.clear();
        session_->editPath(-1);
        emit pathSelectionChanged();
        updateCursorShape();
    }
    update();
}

void CanvasWidget::letTypePathGo()
{
    if (!std::exchange(tools_->typePathMoves, false)) return;
    pathSel_.clear();
    emit pathSelectionChanged();
    update();
}

bool CanvasWidget::editingLiveShape() const
{
    if (session_->editedPath() != Session::kLayerPath) return false;
    const img::Layer* l = session_->doc().activeLayer();
    return l && l->shape && l->vmask && l->vmask->live; // le tracé peut être déjà en cours de glisser
}

void CanvasWidget::dropLiveShape()
{
    if (!editingLiveShape()) return;
    img::Layer* l = session_->doc().activeLayer();
    l->vmask->live.reset();
    l->vmask->liveStamp = {};
}

bool CanvasWidget::liveShapeEditAllowed(const QString& title)
{
    return !editingLiveShape() || liveShapeToPathAllowed(title);
}

void CanvasWidget::spotSourceAlert()
{
    const QString key = QStringLiteral("dialogs/spotHealingSourceSkip");
    if (QSettings().value(key).toBool()) return;
    QMessageBox box(QMessageBox::Information, QStringLiteral("Imagine"),
                    tr("L'outil Correcteur localisé échantillonne lui-même les pixels et corrige un défaut en une seule étape. Pour définir la source, "
                       "utilisez l'outil Correcteur."),
                    QMessageBox::Ok | QMessageBox::Cancel, this);
    box.setObjectName(QStringLiteral("spotHealingSource"));
    box.button(QMessageBox::Ok)->setText(tr("Continuer"));
    box.setDefaultButton(QMessageBox::Ok);
    auto* skip = new QCheckBox(tr("Ne plus afficher"));
    box.setCheckBox(skip);
    if (box.exec() == QMessageBox::Ok && skip->isChecked()) QSettings().setValue(key, true);
}

bool CanvasWidget::liveShapeToPathAllowed(const QString& title)
{
    if (QSettings().value(QStringLiteral("dialogs/liveShapeToPathSkip")).toBool()) return true;
    QMessageBox box(QMessageBox::Information, title, tr("Cette opération va transformer une forme dynamique en tracé normal. Continuer ?"),
                    QMessageBox::Yes | QMessageBox::No, this);
    box.setObjectName(QStringLiteral("liveShapePrompt"));
    box.button(QMessageBox::Yes)->setText(tr("Oui"));
    box.button(QMessageBox::No)->setText(tr("Non"));
    box.setDefaultButton(QMessageBox::Yes);
    auto* skip = new QCheckBox(tr("Ne plus afficher"));
    box.setCheckBox(skip);
    ++liveQuestions_;
    const bool yes = box.exec() == QMessageBox::Yes;
    --liveQuestions_;
    // « Ne plus afficher » ne compte qu'avec Oui (PhotoCraft)
    if (yes && skip->isChecked()) QSettings().setValue(QStringLiteral("dialogs/liveShapeToPathSkip"), true);
    return yes;
}

// Le tracé choisi : contour bleu de 1 pixel ; avec un outil de tracé, ses ancrages (pleins quand ils sont choisis) et
// les tangentes des points choisis
img::Path CanvasWidget::draggedShape(std::optional<img::LiveShape>* live) const
{
    QPointF a = shapeStart_, b = shapeEnd_;
    const bool shift = shapeMods_ & Qt::ShiftModifier, alt = shapeMods_ & Qt::AltModifier;
    const bool onPixels = extras_.prefs.vectorsOnPixels;
    if (tools_->tool == Tool::Line) {
        if (onPixels) a = {std::round(a.x()), std::round(a.y())}, b = {std::round(b.x()), std::round(b.y())};
        if (shift) {
            // À 30° d'un axe ou moins, sur cet axe, à la distance du pointeur ; sinon sur la diagonale, au plus petit des deux
            // écarts (PhotoCraft #13243)
            const QPointF d = b - a;
            const double w = std::abs(d.x()), h = std::abs(d.y()), flat = std::tan(M_PI / 6), side = std::min(w, h);
            if (h <= w * flat) b.setY(a.y());
            else if (w <= h * flat) b.setX(a.x());
            else b = a + QPointF(std::copysign(side, d.x()), std::copysign(side, d.y()));
        }
        if (live) *live = ToolState::shapeLive(Tool::Line, tools_->shape, a.x(), a.y(), b.x() - a.x(), b.y() - a.y());
        return ToolState::shapePath(Tool::Line, tools_->shape, a.x(), a.y(), b.x() - a.x(), b.y() - a.y());
    }
    // L'outil Image trace la forme choisie dans sa barre d'options, l'outil Plan de travail un rectangle
    const bool frame = tools_->tool == Tool::Frame;
    const Tool tool = frame ? ToolState::frameShapeTool(tools_->frame.shape) : tools_->tool == Tool::Artboard ? Tool::Rectangle : tools_->tool;
    const ToolState::ShapeSettings settings = frame ? tools_->frameShapeSettings() : tools_->tool == Tool::Artboard ? ToolState::ShapeSettings{} : tools_->shape;
    using Shape = ToolState::ShapeSettings;
    const bool constrained = tools_->tool == Tool::Rectangle || tools_->tool == Tool::EllipseShape;
    const ToolState::ShapeGear& gear = settings.gear(tool);
    const bool square = shift != (constrained && gear.constraint == Shape::Square), center = alt != (constrained && gear.fromCenter);
    double w = b.x() - a.x(), h = b.y() - a.y(), x = a.x(), y = a.y();
    const bool kept = square || (constrained && ((gear.constraint == Shape::FixedSize && gear.fixedWidth > 0 && gear.fixedHeight > 0) ||
                                                 (gear.constraint == Shape::Proportional && gear.ratioWidth > 0 && gear.ratioHeight > 0)));
    if (constrained && gear.constraint == Shape::FixedSize && gear.fixedWidth > 0 && gear.fixedHeight > 0) {
        // Taille fixe : le coin suit le pointeur (ou le centre, à partir du centre)
        w = gear.fixedWidth;
        h = gear.fixedHeight;
        x = center ? b.x() - w / 2 : b.x();
        y = center ? b.y() - h / 2 : b.y();
    } else {
        if (square) { // carré, cercle : le petit côté du glisser (PhotoCraft #13222)
            const double side = std::min(std::abs(w), std::abs(h));
            w = std::copysign(side, w);
            h = std::copysign(side, h);
        }
        if (constrained && gear.constraint == Shape::Proportional && gear.ratioWidth > 0 && gear.ratioHeight > 0) {
            const double k = std::min(std::abs(w) / gear.ratioWidth, std::abs(h) / gear.ratioHeight);
            w = std::copysign(gear.ratioWidth * k, w);
            h = std::copysign(gear.ratioHeight * k, h);
        }
        if (center) {
            x -= w;
            y -= h;
            w *= 2;
            h *= 2;
        }
    }
    // Rectangle normalisé : la forme ne dépend pas du sens du glisser. Sur la grille de pixels, il s'agrandit aux pixels entiers
    // qui l'entourent, au millième près ; un carré, une taille fixe ou des proportions vont au plus proche. Sans la préférence,
    // il garde les fractions du glisser (PhotoCraft #19006, craft-libs BoxPixels)
    const bool boxed = tools_->tool == Tool::Rectangle || tools_->tool == Tool::EllipseShape || tools_->tool == Tool::Triangle || tools_->tool == Tool::Polygon ||
                       tools_->tool == Tool::Star;
    const QRectF drawn = QRectF(x, y, w, h).normalized();
    x = drawn.x(), y = drawn.y(), w = drawn.width(), h = drawn.height();
    if (boxed && onPixels && !kept) {
        const auto outward = [](double v, bool up) { return std::abs(v - std::round(v)) <= 1e-3 ? std::round(v) : up ? std::ceil(v) : std::floor(v); };
        w = outward(x + w, true), h = outward(y + h, true);
        x = outward(x, false), y = outward(y, false);
        w -= x, h -= y;
    } else if (!boxed || onPixels) {
        x = std::round(x), y = std::round(y), w = std::round(w), h = std::round(h);
    }
    if (w < 1 || h < 1) return {};
    if (shift && tool == Tool::CustomShape) { // une forme personnalisée garde ses propres proportions
        return img::fitPath(ToolState::customShape(settings).path, x, y, w, h, true);
    }
    if (square && tool == Tool::Triangle) { // triangle équilatéral, inscrit dans le cercle du carré (#13350)
        const double half = w / 2 * std::sqrt(3.0) / 2;
        x += w / 2 - half;
        h = 0.75 * w;
        w = 2 * half;
    }
    if (live && !frame && tools_->tool != Tool::Artboard) *live = ToolState::shapeLive(tool, settings, x, y, w, h);
    return ToolState::shapePath(tool, settings, x, y, w, h);
}

void CanvasWidget::commitShape(const img::Path& shape, std::optional<img::LiveShape> live)
{
    if (shape.empty()) return;
    const ToolState::ShapeSettings& s = tools_->shape;
    QString base = ToolState::shapeBaseName(tools_->tool);
    // Un calque de forme personnalisée porte le nom de sa forme, chacune comptée à part (PhotoCraft #13459)
    if (tools_->tool == Tool::CustomShape)
        if (const std::string own = ToolState::customShape(s).name; !own.empty()) base = QString::fromStdString(own);
    // Un glisser est un état au nom de l'outil, pour un calque comme pour un tracé ; le Rectangle et l'Étoile gardent
    // « Nouveau calque de forme » (PhotoCraft #13244, #13354, #13223, #13300, #13461)
    const bool named = tools_->tool == Tool::Line || tools_->tool == Tool::Triangle || tools_->tool == Tool::EllipseShape || tools_->tool == Tool::Polygon ||
                       tools_->tool == Tool::CustomShape;
    const QString step = named ? toolName(tools_->tool) : QString();
    switch (s.mode) {
    case ToolState::ShapeMode::Shape: {
        // Le mode Masque ou une couche alpha ciblée prend la forme en gris, sans calque (PhotoCraft #33437)
        if (session_->alphaTarget() >= 0) {
            session_->fillShapePixels(shape, session_->docColor(toToolColor(tools_->foreground)), {}, true, toolName(tools_->tool));
            break;
        }
        const img::Layer* l = session_->doc().activeLayer();
        const QColor fill = s.fill.isValid() ? s.fill : tools_->foreground;
        const std::optional<img::PathOp> joins = !l || !l->shape ? std::nullopt : shapePressOp_ ? shapePressOp_ : s.newLayer ? std::nullopt : std::optional(tools_->pathOp);
        // Dans un calque de forme, les contours de la forme sont réunis avant l'opération : les trous d'une forme
        // personnalisée ne percent qu'elle, et les pointes d'un trait coupent le calque avec lui (PhotoCraft)
        std::optional<img::Path> one;
        if (joins && shape.subpaths.size() > 1 && (tools_->tool == Tool::CustomShape || tools_->tool == Tool::Line)) {
            one = img::asOneComponent(shape, l->vmask ? l->vmask->path.rule : shape.rule); // la règle du calque remplira le composant (#13469)
            const bool line = tools_->tool == Tool::Line;
            if (!one && (!line || joins == img::PathOp::Intersect)) {
                emit message(line ? tr("Ce trait ne peut pas être intersecté d'un bloc avec le calque de forme : choisissez Nouveau calque.")
                             : shapePressOp_ ? tr("Cette forme personnalisée ne peut pas s'ajouter à un calque de forme avec une opération de tracé : choisissez Nouveau calque et commencez le glisser sans Maj ni Alt.")
                                             : tr("Cette forme personnalisée ne peut pas s'ajouter à un calque de forme avec une opération de tracé : choisissez Nouveau calque."));
                break;
            }
        }
        const img::Path& added = one ? *one : shape;
        if (joins && l->uid == placedCustomShape_) placedCustomShape_ = 0;
        // Le Trait et la Forme personnalisée ajoutent toujours sous leur nom (PhotoCraft #13244, #13461)
        const QString ownStep = tools_->tool == Tool::Line || tools_->tool == Tool::CustomShape ? step : tr("Ajouter une forme");
        // Avec Maj ou Alt à l'appui, l'état porte le nom de l'outil (PhotoCraft #13320, #25225, #25591)
        const QString pressLabel = tools_->tool == Tool::Rectangle ? tr("Outil Rectangle") : tools_->tool == Tool::EllipseShape ? tr("Outil Ellipse") : tools_->tool == Tool::Triangle ? tr("Outil Triangle") : tools_->tool == Tool::Polygon ? tr("Outil Polygone") : ownStep;
        const bool joining = joins.has_value();
        const uint64_t onto = joining ? l->uid : 0;
        const size_t before = joining && l->vmask ? l->vmask->path.subpaths.size() : 0;
        addedComponent_ = {};
        const auto boxed = qScopeGuard([&] { // le cadre de redimensionnement entoure ce seul composant (PhotoCraft #34018)
            const img::Layer* now = session_->doc().activeLayer();
            if (before > 0 && now && now->uid == onto && now->vmask && now->vmask->path.subpaths.size() > before) addedComponent_ = {onto, before, now->vmask->path.subpaths.size()};
            if (before > 0) update();
        });
        if (shapePressOp_ && l && l->shape) session_->addToShapeLayer(added, *shapePressOp_, pressLabel);
        else if (!s.newLayer && l && l->shape) session_->addToShapeLayer(added, tools_->pathOp, ownStep);
        else {
            // Les outils de forme (sauf Forme personnalisée) donnent une forme dynamique (PhotoCraft) : ses paramètres
            // restent modifiables
            if (live) live = img::liveIfMatches(*live, shape);
            const int made = session_->newShapeLayer(shape, session_->docColor(toToolColor(fill)), base, ToolState::shapeStroke(s), step, true, live, s.alignEdges, ToolState::shapeFill(s));
            if (tools_->tool == Tool::CustomShape && made >= 0) placedCustomShape_ = session_->doc().layer(made).uid;
        }
        break;
    }
    case ToolState::ShapeMode::Path: {
        const bool fresh = !session_->pathAt(session_->chosenPath());
        img::Path* p = session_->pathAt(session_->drawingPath());
        // La forme s'ajoute en un seul composant ; à défaut son premier contour prend l'opération, les autres gardent la leur
        // (PhotoCraft)
        img::Path added = img::asOneComponent(shape, p->rule).value_or(shape);
        added.subpaths.front().op = shapePressOp_.value_or(tools_->pathOp);
        const size_t first = p->subpaths.size();
        p->subpaths.insert(p->subpaths.end(), std::make_move_iterator(added.subpaths.begin()), std::make_move_iterator(added.subpaths.end()));
        session_->pathEdited(!step.isEmpty() ? step : fresh ? tr("Nouveau tracé de travail") : base);
        if (const img::Path* left = session_->pathAt(session_->chosenPath())) drawnWork_.emplace(*left, first);
        break;
    }
    case ToolState::ShapeMode::Pixels: {
        img::FillOptions o;
        o.mode = s.blend;
        o.opacity = static_cast<float>(s.opacity) / 100.f;
        session_->fillShapePixels(shape, session_->docColor(toToolColor(tools_->foreground)), o, s.antialias, base);
        break;
    }
    }
}

const img::Path* CanvasWidget::otherPath(Qt::KeyboardModifiers mods) const
{
    if (!showTargetPath_ || session_->transformingPath() || session_->transformingSymmetry()) return nullptr;
    if (!ToolState::pathTool(tools_->tool) && !lendsPathSelection(mods)) return nullptr;
    const int active = session_->activePath();
    return session_->pathAt(session_->editedPath() != active ? active : session_->shownWorkPath());
}

void CanvasWidget::paintPaths(QPainter& p)
{
    paintFramePlaceholders(p);
    if (drag_ == Drag::Shape) {
        // Aperçu de la forme en cours : son contour
        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(theme::pathColor(tools_->pathColor), std::clamp(tools_->pathThickness, 0.5, 8.0)));
        p.setBrush(Qt::NoBrush);
        for (const img::Subpath& s : draggedShape().subpaths) {
            QPolygonF poly;
            for (const img::PathPoint& q : img::flatten(s, 0.25 / std::max(zoom_, 0.01))) poly << fromDoc(QPointF(q.x, q.y));
            p.drawPolygon(poly);
        }
        p.restore();
    }
    // Le tracé de travail qui n'est pas choisi, avec un outil qui peut le modifier (PhotoCraft overlay shown_paths) ; ou le
    // tracé choisi, quand l'outil modifie celui de travail
    const auto outlineOther = [&](const img::Path& other) {
        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);
        const QColor color = theme::pathColor(tools_->pathColor);
        p.setPen(QPen(color, std::clamp(tools_->pathThickness, 0.5, 8.0)));
        p.setBrush(Qt::NoBrush);
        for (const img::Subpath& s : other.subpaths) {
            QPolygonF poly;
            for (const img::PathPoint& q : img::flatten(s, 0.25 / std::max(zoom_, 0.01))) poly << fromDoc(QPointF(q.x, q.y));
            if (s.closed) p.drawPolygon(poly);
            else p.drawPolyline(poly);
        }
        if (ToolState::pathTool(tools_->tool)) {
            p.setRenderHint(QPainter::Antialiasing, false);
            p.setPen(QPen(color, 1));
            p.setBrush(Qt::white);
            for (const img::Subpath& s : other.subpaths)
                for (const img::Knot& k : s.knots) {
                    const QPointF a = fromDoc(QPointF(k.anchor.x, k.anchor.y));
                    p.drawRect(QRectF(a.x() - 3, a.y() - 3, 6, 6));
                }
        }
        p.restore();
    };
    if (const img::Path* work = otherPath(mods_)) outlineOther(*work);
    if (tools_->tool == Tool::PathSelection && !tools_->typePathMoves && showTargetPath_ && session_->activePath() == -1 && session_->hasTypePath() && !session_->isTransforming())
        if (const img::Path* typed = session_->pathAt(Session::kLayerPath)) outlineOther(*typed);
    for (const int i : showTargetPath_ ? convertedShapes() : std::vector<int>()) outlineOther(session_->doc().layer(i).vmask->path);
    // Un autre outil ne montre que le tracé choisi, pas les composants collés dans le tracé de travail
    const bool edits = ToolState::pathTool(tools_->tool) || pathLent_ || lendsPathSelection(mods_);
    const img::Path* path = edits ? currentPath() : session_->pathAt(session_->activePath());
    // Caché par Échap ; Ctrl, qui prête la Sélection directe, le remontre
    if (session_->editedPath() == Session::kLayerPath && !(mods_ & Qt::ControlModifier) && shapePutAway()) path = nullptr;
    // Transformation libre du tracé : le tracé tel que la boîte le montre, sans ses points
    const img::Path transformed = pathTransformPreview();
    const bool pathTransforming = session_->transformingPath();
    if (pathTransforming) path = &transformed;
    const bool tool = ToolState::pathTool(tools_->tool) && !pathTransforming;
    const bool magneticPen = magnetic_ && polygonTool_ == Tool::FreeformPen;
    if ((!path || path->empty() || (!showTargetPath_ && !session_->transformingSymmetry())) && freeform_.empty() && !magneticPen) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    // Couleur et épaisseur des Options de tracé (les points gardent 1 px)
    const QColor blue = theme::pathColor(tools_->pathColor);
    p.setPen(QPen(blue, std::clamp(tools_->pathThickness, 0.5, 8.0)));
    p.setBrush(Qt::NoBrush);
    const auto pt = [&](img::PathPoint q) { return fromDoc(QPointF(q.x, q.y)); };
    if (path) {
        for (const img::Subpath& s : path->subpaths) {
            const std::vector<img::PathPoint> pts = img::flatten(s, 0.25 / std::max(zoom_, 0.01));
            QPolygonF poly;
            for (const img::PathPoint& q : pts) poly << pt(q);
            if (s.closed) p.drawPolygon(poly);
            else p.drawPolyline(poly);
        }
    }
    if (magneticPen) {
        QPolygonF poly;
        for (const QPointF& point : magneticOutline()) poly << fromDoc(point);
        p.drawPolyline(poly);
        p.save();
        p.setPen(QPen(blue, 1));
        p.setBrush(Qt::white);
        for (const size_t index : magnetic_->anchors())
            p.drawRect(QRectF(poly[static_cast<qsizetype>(index)] - QPointF(2, 2), QSizeF(4, 4)));
        p.restore();
    }
    if (!freeform_.empty()) {
        QPolygonF poly;
        for (const img::PathPoint& q : freeform_) poly << pt(q);
        if (drag_ == Drag::None) poly << fromDoc(currentDoc_);
        p.drawPolyline(poly);
    }
    // Plume › Élastique : du dernier point du tracé en cours au pointeur, avec la tangente sortante de ce point
    if (path && tools_->tool == Tool::Pen && tools_->rubberBand && drag_ == Drag::None && penSub_ >= 0 && penSub_ < static_cast<int>(path->subpaths.size())) {
        const img::Subpath& sp = path->subpaths[static_cast<size_t>(penSub_)];
        if (!sp.closed && !sp.knots.empty()) {
            const img::Knot& last = sp.knots.back();
            const img::PathPoint end{currentDoc_.x(), currentDoc_.y()};
            img::Subpath seg;
            seg.knots = {last, img::Knot::corner(end.x, end.y)};
            QPolygonF poly;
            for (const img::PathPoint& q : img::flatten(seg, 0.25 / std::max(zoom_, 0.01))) poly << pt(q);
            p.drawPolyline(poly);
        }
    }
    // Plume de courbure › Élastique : la courbe que tracerait le clic suivant, sur tous les segments qu'il change. Rien sur un
    // point que l'appui prendrait seulement (craft-libs, curvature_mode.rs)
    if (path && tools_->tool == Tool::CurvaturePen && tools_->rubberBand && hover_ && drag_ == Drag::None && penSub_ >= 0 && penSub_ < static_cast<int>(path->subpaths.size())) {
        const PathGrab under = pathHit(lastPos_, false);
        const bool grabs = under.part == 0 && under.sub == penSub_ && under.knot >= static_cast<int>(penKept_) && !penClosesAt(lastPos_);
        img::Subpath next = path->subpaths[static_cast<size_t>(penSub_)];
        if (!next.closed && !next.knots.empty() && !grabs) {
            const size_t from = penKept_ > 0 ? std::min(penKept_, next.knots.size()) - 1 : 0;
            next.knots.push_back(img::Knot::corner(currentDoc_.x(), currentDoc_.y()));
            next.knots.back().smooth = true;
            updateCurvature(next, penKept_);
            next.knots.erase(next.knots.begin(), next.knots.begin() + static_cast<std::ptrdiff_t>(from));
            QPolygonF poly;
            for (const img::PathPoint& q : img::flatten(next, 0.25 / std::max(zoom_, 0.01))) poly << pt(q);
            QPen dashed = p.pen();
            dashed.setStyle(Qt::DashLine);
            p.save();
            p.setPen(dashed);
            p.drawPolyline(poly);
            p.restore();
        }
    }
    if (path && tool && !anchorsAway()) {
        p.setRenderHint(QPainter::Antialiasing, false);
        for (const PathGrab& g : penHandles()) { // la tangente du point précédent ; celles du dernier viennent avec les points choisis
            if (pathSel_.count({g.sub, g.knot})) continue;
            const img::Knot& k = path->subpaths[static_cast<size_t>(g.sub)].knots[static_cast<size_t>(g.knot)];
            const QPointF end = pt(g.part == 1 ? k.in : k.out);
            p.setPen(QPen(blue, 1));
            p.drawLine(pt(k.anchor), end);
            p.setBrush(blue);
            p.drawEllipse(end, 2.5, 2.5);
            p.setBrush(Qt::NoBrush);
        }
        // Un segment cliqué par la Sélection directe : ses deux points sont choisis mais restent creux, comme dans Photoshop
        const auto segment = picksSegments(tools_->tool) ? selectedSegment() : std::set<std::pair<int, int>>{};
        for (int si = 0; si < static_cast<int>(path->subpaths.size()); ++si) {
            const auto& knots = path->subpaths[static_cast<size_t>(si)].knots;
            for (int ki = 0; ki < static_cast<int>(knots.size()); ++ki) {
                const img::Knot& k = knots[static_cast<size_t>(ki)];
                const bool chosen = pathSel_.count({si, ki}) > 0;
                const QPointF a = pt(k.anchor);
                if (chosen) {
                    p.setPen(QPen(blue, 1));
                    for (const img::PathPoint& h : {k.in, k.out})
                        if (!(h == k.anchor)) {
                            p.drawLine(a, pt(h));
                            p.setBrush(blue);
                            p.drawEllipse(pt(h), 2.5, 2.5);
                            p.setBrush(Qt::NoBrush);
                        }
                }
                p.setPen(QPen(blue, 1));
                p.setBrush(chosen && !segment.contains({si, ki}) ? QBrush(blue) : QBrush(Qt::white));
                p.drawRect(QRectF(a.x() - 3, a.y() - 3, 6, 6));
            }
        }
    }
    p.restore();
}

// Options de transf. sur un seul calque vidéo vide à l'origine, dont l'image montrée a des pixels : tout le canevas (PhotoCraft
// #27189). Pas avec une sélection, des calques liés ou un métrage
std::optional<QRectF> CanvasWidget::videoControlsFrame() const
{
    const img::Document& doc = session_->doc();
    const img::Layer* l = doc.activeLayer();
    if (!l || !img::isVideo(*l) || !l->video->path.empty() || doc.selectedLayers().size() != 1 || doc.hasSelection() || session_->hasFloatingPixels() ||
        session_->maskTransformTarget() || !session_->transformMembers().empty() || !img::hasContent(*l))
        return std::nullopt;
    return QRectF(session_->docRect());
}

std::optional<std::array<QPointF, 4>> CanvasWidget::moveControlsBox() const
{
    // La boîte que la Transformation manuelle ouvrirait sur les calques choisis, à l'écran (PhotoCraft transform_controls.rs)
    const img::Document& doc = session_->doc();
    const int a = doc.activeOrNone();
    if (a < 0 || isTransforming() || !extras_.transformControls) return std::nullopt;
    const std::vector<int> chosen = doc.selectedLayers();
    const bool several = chosen.size() > 1, limited = doc.hasSelection();
    // Les calques liés en sont ; un masque délié ou une couche visés se transforment seuls (PhotoCraft #25373)
    const std::optional<img::Rect> joined = session_->severalFrame();
    const auto whole = [](const img::Layer& l) { return l.group || l.text || l.shape || l.smart; };
    if (!several) {
        const img::Layer& l = doc.layer(a);
        // Avec une sélection, un calque qui bouge entier n'a pas de cadre (#21860) ; sans elle, ni l'Arrière-plan (#11101),
        // ni un calque masqué ou verrouillé en position (#25466)
        if (limited ? whole(l) : l.background || !l.visible || (l.locks & (img::LockPosition | img::LockAll))) return std::nullopt;
    }
    img::Rect b = joined.value_or(img::Rect{});
    for (const int i : joined ? std::vector<int>{} : session_->maskTransformTarget() ? std::vector<int>{a} : chosen) {
        img::Rect content;
        for (int k = doc.subtreeStart(i); k <= i; ++k) content = content.united(k < i ? Session::memberFrame(doc.layer(k)) : img::layerFrame(doc.layer(k)));
        // La sélection qui limite un calque est son cadre (#5297), ou rien si elle ne prend rien de lui
        if (limited && !whole(doc.layer(i))) content = content.intersected(doc.selection().bounds()).empty() ? img::Rect{} : doc.selection().bounds();
        b = b.united(content);
    }
    if (b.empty()) return std::nullopt; // rien à déplacer (un paragraphe vidé garde pourtant son cadre)
    QRectF r(b.x, b.y, b.w, b.h);
    if (!several && !joined)
        if (const auto box = session_->smartBox(a)) { // tournée avec l'objet dynamique, comme la Transformation manuelle
            std::array<QPointF, 4> out;
            const QPointF corners[4] = {box->first.topLeft(), box->first.topRight(), box->first.bottomRight(), box->first.bottomLeft()};
            for (size_t i = 0; i < 4; ++i) {
                const auto [x, y] = box->second.apply(corners[i].x(), corners[i].y());
                out[i] = fromDoc(QPointF(x, y));
            }
            return out;
        }
    if (const auto frame = session_->loneTextBox()) r = *frame; // la boîte de Transformation manuelle
    if (const auto video = videoControlsFrame()) r = *video;
    return std::array<QPointF, 4>{fromDoc(r.topLeft()), fromDoc(r.topRight()), fromDoc(r.bottomRight()), fromDoc(r.bottomLeft())};
}

std::optional<QRectF> CanvasWidget::moveControlsRect() const
{
    const auto q = moveControlsBox();
    if (!q) return std::nullopt;
    return QPolygonF({(*q)[0], (*q)[1], (*q)[2], (*q)[3]}).boundingRect();
}

// Les huit poignées d'un cadre, puis son centre
static std::array<QPointF, 9> controlPoints(const std::array<QPointF, 4>& q)
{
    std::array<QPointF, 9> out;
    for (size_t i = 0; i < 4; ++i) {
        out[2 * i] = q[i];
        out[2 * i + 1] = (q[i] + q[(i + 1) % 4]) / 2;
    }
    out[8] = (q[0] + q[1] + q[2] + q[3]) / 4;
    return out;
}

int CanvasWidget::moveControlAt(QPointF pos) const
{
    const auto box = moveControlsBox();
    if (!box) return -1;
    const auto pts = controlPoints(*box);
    const bool pivot = tools_->showReferencePoint && QLineF(pos, pts[8]).length() <= 5;
    // Bandes mesurées, en pixels d'écran à tout zoom, d'une boîte droite de plus de 47 pixels (PhotoCraft #28324, #28325, #28327) :
    // hors de la boîte le coin jusqu'à 11, le côté de 0,5 à 12,5, puis la rotation jusqu'à 24,5 (7,5, 10,5 et 23,5 à une autre
    // échelle d'écran que 100 %) ; dedans, 11 autour d'un coin ou du milieu d'un côté. La ligne et le reste de la boîte sont à
    // l'outil Déplacement.
    const QRectF r(pts[0], pts[4]);
    const double px = devicePixelRatioF();
    const bool plain = std::abs(px - 1) < 1e-3;
    const double corner = plain ? 11 : 7.5, edge = plain ? 12.5 : 10.5, turn = plain ? 24.5 : 23.5;
    if (viewRotation().isIdentity() && pts[0].y() == pts[2].y() && pts[0].x() == pts[6].x() && r.width() * px > 47 && r.height() * px > 47) {
        const auto around = [&](size_t i, double reach) { return std::max(std::abs(pos.x() - pts[i].x()), std::abs(pos.y() - pts[i].y())) * px <= reach; };
        const double dx = std::max(r.left() - pos.x(), pos.x() - r.right()) * px, dy = std::max(r.top() - pos.y(), pos.y() - r.bottom()) * px;
        for (size_t i = 0; i < 8; i += 2)
            if (around(i, corner)) return int(i);
        if (dx <= 0.5 && dy <= 0.5) {
            for (size_t i = 0; i < 8; ++i)
                if (around(i, 11)) return int(i);
            return pivot ? 8 : -1;
        }
        const double out = std::max(dx, dy);
        if (out <= edge && dx <= 0.5) return pos.y() < r.top() ? 1 : 5;
        if (out <= edge && dy <= 0.5) return pos.x() < r.left() ? 7 : 3;
        return out <= turn ? kMoveControlTurn : -1;
    }
    for (int i = 0; i < 8; ++i)
        if (std::abs(pos.x() - pts[static_cast<size_t>(i)].x()) <= 5 && std::abs(pos.y() - pts[static_cast<size_t>(i)].y()) <= 5) return i;
    // Le point de référence, au centre : le tirer ouvre la transformation et le déplace, pas le calque (PhotoCraft)
    return pivot ? 8 : -1;
}
// La ligne d'une boîte droite, à un demi-pixel d'écran près : un glisser qui y commence déplace ce qu'elle entoure, quel que
// soit le pixel dessous (PhotoCraft #28324)
bool CanvasWidget::onMoveControlsLine(QPointF pos) const
{
    const auto r = tools_->move.transformControls && viewRotation().isIdentity() ? moveControlsRect() : std::nullopt;
    if (!r) return false;
    const double reach = 0.5 / devicePixelRatioF();
    return r->adjusted(-reach, -reach, reach, reach).contains(pos) && !r->adjusted(reach, reach, -reach, -reach).contains(pos);
}

void CanvasWidget::setPanelHover(int layer)
{
    if (panelHover_ == layer) return;
    panelHover_ = layer;
    updateHoverOutline();
}

// Le calque montré par « [ » ou « ] », tant que le pointeur reste à moins de 2 pixels ; −1 sinon
int CanvasWidget::cycledLayer(QPoint at) const
{
    if (!hoverCycle_ || std::abs(hoverCycle_->at.x() - at.x()) >= 2 || std::abs(hoverCycle_->at.y() - at.y()) >= 2) return -1;
    for (int i : session_->layersAt(at))
        if (session_->doc().layer(i).uid == hoverCycle_->uid) return i;
    return -1;
}

bool CanvasWidget::stepHoverLayer(bool up)
{
    if (tools_->tool != Tool::Move || tools_->move.autoGroup || !hover_) return false;
    const QPointF d = toDoc(lastPos_);
    const QPoint at(static_cast<int>(std::floor(d.x())), static_cast<int>(std::floor(d.y())));
    const std::vector<int> hits = session_->layersAt(at);
    if (hits.empty()) return true;
    const bool live = hoverCycle_ && std::abs(hoverCycle_->at.x() - at.x()) < 2 && std::abs(hoverCycle_->at.y() - at.y()) < 2;
    if (live && hoverCycle_->uid == 0) return true; // fini jusqu'au prochain mouvement
    const auto from = std::ranges::find(hits, cycledLayer(at));
    const int n = static_cast<int>(hits.size()), k = from == hits.end() ? 0 : static_cast<int>(from - hits.begin());
    const int next = hits[static_cast<size_t>(up ? (k + n - 1) % n : (k + 1) % n)];
    hoverCycle_ = HoverCycle{live ? hoverCycle_->at : at, next == session_->doc().activeOrNone() ? 0 : session_->doc().layer(next).uid};
    updateHoverOutline();
    return true;
}

// Règles de PhotoCraft : avec Sélection auto (ou Ctrl sans elle, ou les contrôles de transformation) ; jamais le calque
// actif ni l'arrière-plan, ni quand ce sont les pixels sélectionnés qui se déplaceraient
void CanvasWidget::updateHoverOutline()
{
    QRect r;
    int layer = -1;
    const auto& mv = tools_->move;
    const img::Document& doc = session_->doc();
    if (tools_->tool == Tool::Move && drag_ == Drag::None && !isTransforming()) {
        const bool ctrl = mods_ & Qt::ControlModifier;
        if (ctrl && extras_.smartGuides) update(); // la cible des mesures peut changer sans contour bleu
        if (panelHover_ >= 0 && mv.layersHover) r = session_->layerOutline(panelHover_);
        else if (hover_ && mv.hoverBounds && (mv.autoSelect ? !ctrl : ctrl || mv.transformControls) && !doc.hasSelection()) {
            const QPointF d = toDoc(lastPos_);
            const QPoint at(static_cast<int>(std::floor(d.x())), static_cast<int>(std::floor(d.y())));
            if (hoverCycle_ && (std::abs(hoverCycle_->at.x() - at.x()) >= 2 || std::abs(hoverCycle_->at.y() - at.y()) >= 2)) hoverCycle_.reset();
            int hit = session_->layerAt(at, mv.autoGroup, Session::LayerPick::Movable);
            if (hoverCycle_ && !mv.autoGroup) {
                if (hoverCycle_->uid == 0) hit = -1;
                else if (const int k = cycledLayer(at); k >= 0) hit = k;
                else hoverCycle_.reset();
            }
            if (hit >= 0 && hit != doc.activeOrNone()) {
                r = session_->layerOutline(hit);
                if (!r.isEmpty()) layer = hit;
            }
        }
    } else if (tools_->tool != Tool::Move) {
        hoverCycle_.reset();
    }
    if (layer != rollover_) {
        rollover_ = layer;
        emit rolloverChanged(layer);
    }
    if (r == hoverOutline_) return;
    hoverOutline_ = r;
    update();
}

std::optional<QRectF> CanvasWidget::quickMaskControlsRect() const
{
    if (isTransforming() || drag_ != Drag::None || !extras_.transformControls) return std::nullopt;
    const img::Document& doc = session_->doc();
    const auto q = std::find_if(doc.channels.begin(), doc.channels.end(), [](const img::AlphaChannel& c) { return c.quickMask; });
    if (q == doc.channels.end() || !q->visible) return std::nullopt;
    if (!quickMaskBounds_) {
        // Entré sans sélection : toute l'image ; sinon ce que la couche sélectionne
        const img::Rect b = q->fromNothing ? doc.bounds() : img::selectionFromChannel(*q, doc.width(), doc.height()).bounds();
        quickMaskBounds_ = b.empty() ? std::nullopt : std::optional(b);
    }
    if (!*quickMaskBounds_) return std::nullopt;
    const img::Rect b = **quickMaskBounds_;
    const QRectF r(fromDoc(QPointF(b.x, b.y)), fromDoc(QPointF(b.x + b.w, b.y + b.h)));
    if (const auto layer = moveControlsRect(); layer && *layer == r) return std::nullopt; // le même cadre que le calque
    return r;
}

void CanvasWidget::paintMoveControls(QPainter& p)
{
    if (objectControlsHidden_ || tools_->tool != Tool::Move || !tools_->move.transformControls) return;
    p.save();
    std::optional<std::array<QPointF, 4>> mask;
    if (const auto r = quickMaskControlsRect()) mask = std::array<QPointF, 4>{r->topLeft(), r->topRight(), r->bottomRight(), r->bottomLeft()};
    const auto layer = moveControlsBox();
    for (const auto& q : {mask, layer}) {
        if (!q) continue;
        p.setPen(QPen(QColor(0, 120, 215), 1));
        p.setBrush(Qt::NoBrush);
        const auto pts = controlPoints(*q);
        const bool upright = pts[0].y() == pts[2].y() && pts[0].x() == pts[6].x() && pts[2].x() == pts[4].x() && pts[4].y() == pts[6].y();
        if (upright) p.drawRect(QRectF(pts[0], pts[4]).adjusted(0.5, 0.5, -0.5, -0.5));
        else p.drawPolygon(QPolygonF({pts[0], pts[2], pts[4], pts[6]}));
        p.setBrush(Qt::white);
        for (size_t i = 0; i < 8; ++i) p.drawRect(QRectF(pts[i] - QPointF(3, 3), QSizeF(6, 6)));
    }
    if (layer && tools_->showReferencePoint) drawReferencePoint(p, controlPoints(*layer)[8]);
    p.restore();
}
