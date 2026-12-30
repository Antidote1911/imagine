#include "liquifydialog.h"

#include "canvaswidget.h"
#include "fullwindow.h"
#include "icons.h"
#include "preferences.h"
#include "recordedstate.h"
#include "scaledslider.h"
#include "screenzoom.h"
#include "session.h"

#include "core/document.h"
#include "core/layer.h"
#include "core/liquify.h"
#include "core/mask.h"
#include "core/smartobject.h"

#include <QApplication>
#include <QCoreApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDataStream>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QTabletEvent>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <deque>
#include <type_traits>

namespace {

LiquifyDialog* gCurrent = nullptr;

// Le dernier maillage validé (Options de chargement du maillage › Charger le dernier maillage)
std::optional<img::LiquifyField>& lastMesh()
{
    static std::optional<img::LiquifyField> mesh;
    return mesh;
}

// Le calque choisi dans Utiliser à la dernière ouverture (0 : Tous les calques)
uint64_t gBackdropLayer = 0;

// Les couleurs des listes Couleur du maillage et Couleur du masque, dans l'ordre de Photoshop
struct NamedColor {
    const char* name;
    QColor color;
};
const NamedColor kColors[] = {
    {QT_TRANSLATE_NOOP("LiquifyDialog", "Rouge"), QColor(255, 0, 0)},   {QT_TRANSLATE_NOOP("LiquifyDialog", "Jaune"), QColor(255, 255, 0)},
    {QT_TRANSLATE_NOOP("LiquifyDialog", "Vert"), QColor(0, 255, 0)},    {QT_TRANSLATE_NOOP("LiquifyDialog", "Cyan"), QColor(0, 255, 255)},
    {QT_TRANSLATE_NOOP("LiquifyDialog", "Bleu"), QColor(0, 0, 255)},    {QT_TRANSLATE_NOOP("LiquifyDialog", "Magenta"), QColor(255, 0, 255)},
    {QT_TRANSLATE_NOOP("LiquifyDialog", "Gris"), QColor(128, 128, 128)},
};

// Fichier de maillage : en-tête, bornes, pas, puis les décalages et le masque de blocage
constexpr quint32 kMeshMagic = 0x494d4c51; // « IMLQ »

std::optional<img::LiquifyMesh> recordedMesh(const std::vector<std::string>& values)
{
    if (values.empty() || !values.front().starts_with("l:")) return {};
    return img::decodeLiquify(std::string_view(values.front()).substr(2));
}

Session::Filter liquifyFilter(std::shared_ptr<const img::LiquifyMesh> mesh)
{
    return [mesh = std::move(mesh)](img::Plane& p, const img::FilterArea&, const img::Mask& sel) { return img::liquifyLayer(p, sel, mesh->field, mesh->pinEdges); };
}

} // namespace

// Outils de la colonne de gauche, dans l'ordre de PhotoCraft (celui de Photoshop, plus Tourbillon antihoraire et Lasso)
enum class LiquifyUiTool { ForwardWarp, Reconstruct, Smooth, Twirl, TwirlCcw, Pucker, Bloat, PushLeft, Freeze, Thaw, Lasso, Face, Hand, Zoom };

class LiquifyView;

class LiquifyDialog : public QDialog, public RecordedState {
public:
    // Contexte de traduction propre à la boîte (pas de Q_OBJECT : classe interne au fichier)
    static QString tr(const char* text) { return QCoreApplication::translate("LiquifyDialog", text); }
    LiquifyDialog(QWidget* parent, Session* session);
    ~LiquifyDialog() override { gCurrent = nullptr; }

    std::string recordedState() const override { return img::encodeLiquify(field_, pin_->isChecked()); }
    bool restoreState(const std::vector<std::string>& values) override;

    // Pour les tests
    img::LiquifyField& field() { return field_; }
    LiquifyView* view() const { return view_; }
    void setTool(LiquifyUiTool t);
    bool pinEdges() const { return pin_->isChecked(); }

    // Coup de forme (points du document) : début, suite, fin
    void strokeStart(QPointF doc, double pressure, bool alt);
    void strokeTo(QPointF doc, double pressure);
    void strokeEnd();
    void strokeCancel(); // Échap, changement d'outil ou Ctrl+Z pendant le trait : le champ d'avant revient
    void lasso(const std::vector<std::array<double, 2>>& points, bool freeze);
    void strokeHold(); // la forme tenue immobile : les outils qui agissent sur place continuent
    bool stroking() const { return stroking_; }
    LiquifyUiTool tool() const { return tool_; }
    double brushSize() const { return size_->value(); }
    void setBrushSize(double v) { size_->setValue(v); }
    double brushDensity() const { return density_->value(); }
    void setBrushDensity(double v) { density_->setValue(v); }
    void updateTitle();
    // Annuler et Rétablir défont la déformation même depuis un champ de nombre (PhotoCraft #4134)
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (event->type() != QEvent::KeyPress && event->type() != QEvent::ShortcutOverride) return QDialog::eventFilter(object, event);
        auto* key = static_cast<QKeyEvent*>(event);
        if (!qobject_cast<QAbstractSpinBox*>(object) || !(key->matches(QKeySequence::Undo) || key->matches(QKeySequence::Redo))) return QDialog::eventFilter(object, event);
        event->accept();
        if (event->type() == QEvent::KeyPress) keyPressEvent(key);
        return true;
    }
    bool useStylus() const { return stylus_->isChecked(); }
    void undo();
    void redo();

    // Ce que la vue dessine
    const QImage& image() const { return image_; }
    double proxyScale() const { return proxyScale_; }
    bool showImage() const { return showImage_->isChecked(); }
    bool showMesh() const { return showMesh_->isChecked(); }
    double meshStep() const;
    QColor meshColor() const { return kColors[meshColor_->currentIndex()].color; }
    bool showMask() const { return showMask_->isChecked(); }
    QColor maskColor() const { return kColors[maskColor_->currentIndex()].color; }
    const QImage& maskImage();
    bool showBackdrop() const { return showBackdrop_->isChecked(); }
    const QImage& backdrop();
    // Partie visible d'une grande image agrandie au-delà de l'aperçu réduit, en pleine résolution ; part : pixels du
    // document. Nulle tant qu'elle n'est pas calculée
    const QImage& detail() const { return detail_; }
    const QImage& backdropDetail() const { return backdropDetail_; }
    img::Rect detailRect() const { return detailRect_; }
    void computeDetail(img::Rect part);
    void dropDetail();
    img::Rect bounds() const { return bounds_; }
    int backdropMode() const { return backdropMode_->currentIndex(); } // 0 Devant, 1 Derrière, 2 Fusionné
    double backdropOpacity() const { return backdropOpacity_->value() / 100.0; }

private:
    img::LiquifyBrush brush(bool alt) const;
    void pushUndo();
    void refresh(img::Rect docDirty); // aperçu recalculé dans la zone ; vide : tout
    void fieldReplaced();
    void maskFrom(int mode, int source);
    void maskOp(void (img::LiquifyField::*fn)());
    void composeBackdrop();
    void refreshDetail(img::Rect docDirty);
    void saveMesh();
    void loadMesh(const QString& file);
    void setMesh(const img::LiquifyField& f);
    void stretchMesh(const img::LiquifyField& loaded); // d'une image d'une autre taille
    void keyPressEvent(QKeyEvent* e) override;
    void reject() override;

    Session* session_;
    img::Rect bounds_; // l'image, ou la place du maillage qu'on modifie
    img::LiquifyField field_;
    bool edited_ = false; // un filtre dynamique qu'on modifie : son maillage est déjà là
    img::Plane input_;    // ce que reçoit le filtre
    std::vector<uint8_t> source_; // le calque réduit (RGBA prémultiplié)
    std::vector<uint8_t> shown_;  // à travers le champ
    std::vector<uint8_t> full_;   // le calque entier, quand l'aperçu est réduit
    std::vector<uint8_t> part_;   // sa partie visible, à travers le champ
    img::Rect detailRect_;
    QImage detail_, backdropDetail_;
    int pw_ = 0, ph_ = 0;
    double proxyScale_ = 1;
    QImage image_;
    QImage mask_;
    bool maskDirty_ = true;
    QImage backdrop_;
    std::optional<img::Document> backdropDoc_;
    int backdropKey_ = -2;

    LiquifyUiTool tool_ = LiquifyUiTool::ForwardWarp;
    bool stroking_ = false, strokeAlt_ = false;
    QPointF last_;
    double lastPressure_ = 1;
    std::deque<img::LiquifyField> undo_, redo_, redoBefore_;

    LiquifyView* view_ = nullptr;
    QButtonGroup* tools_ = nullptr;
    QDoubleSpinBox *size_ = nullptr, *density_ = nullptr, *pressure_ = nullptr, *rate_ = nullptr;
    QCheckBox *stylus_ = nullptr, *pin_ = nullptr;
    QCheckBox *showImage_ = nullptr, *showMesh_ = nullptr, *showMask_ = nullptr, *showBackdrop_ = nullptr, *preview_ = nullptr;
    QComboBox *meshSize_ = nullptr, *meshColor_ = nullptr, *maskColor_ = nullptr, *backdropUse_ = nullptr, *backdropMode_ = nullptr;
    QSpinBox *backdropOpacity_ = nullptr, *amount_ = nullptr;
    QPushButton* loadLast_ = nullptr;
    std::vector<int> backdropLayers_; // index des calques de la liste Utiliser (après « Tous les calques »)
};

class LiquifyView : public QWidget {
public:
    explicit LiquifyView(LiquifyDialog* dlg) : dlg_(dlg), wheelZooms_(Preferences::load().wheelZooms)
    {
        setObjectName(QStringLiteral("liquifyView"));
        setAccessibleName(LiquifyDialog::tr("Aperçu"));
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setMinimumSize(200, 200);
        setAttribute(Qt::WA_OpaquePaintEvent);
        hold_.setInterval(33); // la forme tenue immobile agit 30 fois par seconde
        connect(&hold_, &QTimer::timeout, this, [this] { dlg_->strokeHold(); });
        settle_.setSingleShot(true); // la vue s'arrête : la partie visible en pleine résolution
        settle_.setInterval(80);
        connect(&settle_, &QTimer::timeout, this, [this] { dlg_->computeDetail(visiblePart()); });
    }

    // Repère : point du document → point de la vue
    QPointF toView(QPointF doc) const { return origin_ + doc * scale_; }
    QPointF toDoc(QPointF v) const { return (v - origin_) / scale_; }
    double shownZoom() const { return screenzoom::shown(scale_, *this); }
    QSizeF docSize() const { return {static_cast<double>(dlg_->bounds().w), static_cast<double>(dlg_->bounds().h)}; }
    void fit()
    {
        const QSizeF doc = docSize();
        if (doc.isEmpty() || width() < 30 || height() < 30) return;
        scale_ = std::min({(width() - 20) / doc.width(), (height() - 20) / doc.height(), screenzoom::scale(fullwindow::kMaxFit, *this)});
        origin_ = QPointF((width() - doc.width() * scale_) / 2, (height() - doc.height() * scale_) / 2);
        fitted_ = true;
        viewMoved();
    }
    void zoomTo(double zoom, QPointF at) // le zoom montré
    {
        const QPointF doc = toDoc(at);
        scale_ = screenzoom::scale(std::clamp(zoom, 0.01, 32.0), *this);
        origin_ = at - doc * scale_;
        fitted_ = false;
        viewMoved();
    }
    void zoomTo(double zoom) { zoomTo(zoom, QRectF(rect()).center()); }
    void zoomStep(bool in, QPointF at) { zoomTo(CanvasWidget::nextZoomStop(shownZoom(), in), at); }
    void zoomStep(bool in) { zoomStep(in, QRectF(rect()).center()); }
    void panBy(QPointF d)
    {
        origin_ += d;
        fitted_ = false;
        viewMoved();
    }
    // Zoom, déplacement ou arrière-plan changés
    void viewMoved()
    {
        dlg_->updateTitle();
        if (dlg_->proxyScale() < 1) {
            if (shownZoom() > dlg_->proxyScale()) settle_.start();
            else {
                settle_.stop();
                dlg_->dropDetail();
            }
        }
        update();
    }
    void setSpace(bool down)
    {
        space_ = down;
        updateCursor();
    }
    // Abandonne le geste en cours ; faux s'il n'y en a pas
    bool cancelGesture()
    {
        hold_.stop();
        const Gesture g = std::exchange(gesture_, Gesture::None);
        if (g == Gesture::Stroke) dlg_->strokeCancel();
        else if (g == Gesture::Resize) {
            dlg_->setBrushSize(resizeSize_);
            dlg_->setBrushDensity(resizeDensity_);
        }
        lasso_.clear();
        updateCursor();
        return g != Gesture::None;
    }
    void updateCursor()
    {
        const LiquifyUiTool t = dlg_->tool();
        if (gesture_ == Gesture::Pan) setCursor(Qt::ClosedHandCursor);
        else if (gesture_ == Gesture::Zoom) setCursor(Qt::CrossCursor);
        else if (space_ || t == LiquifyUiTool::Hand) setCursor(Qt::OpenHandCursor);
        else if (t == LiquifyUiTool::Zoom || t == LiquifyUiTool::Lasso) setCursor(Qt::CrossCursor);
        else setCursor(Qt::BlankCursor);
        update();
    }

protected:
    // Un écran d'une autre densité change le pourcentage montré
    bool event(QEvent* e) override
    {
        if (e->type() == QEvent::DevicePixelRatioChange) fitted_ ? fit() : viewMoved();
        return QWidget::event(e);
    }
    void resizeEvent(QResizeEvent*) override
    {
        if (fitted_) fit();
        else viewMoved();
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor(40, 40, 40));
        const QImage& img = dlg_->image();
        const QRectF target(origin_, docSize() * scale_);
        // Damier sous l'image
        {
            static const QBrush checker = [] {
                QImage t(16, 16, QImage::Format_RGB32);
                t.fill(Qt::white);
                QPainter q(&t);
                q.fillRect(8, 0, 8, 8, QColor(204, 204, 204));
                q.fillRect(0, 8, 8, 8, QColor(204, 204, 204));
                q.end();
                return QBrush(t);
            }();
            p.setBrushOrigin(target.topLeft());
            p.fillRect(target & QRectF(rect()), checker);
            p.setBrushOrigin(0, 0);
        }
        p.setRenderHint(QPainter::SmoothPixmapTransform, shownZoom() < 2);
        const img::Rect dr = dlg_->detailRect();
        const QRectF detailTarget(toView(QPointF(dr.x, dr.y)), QSizeF(dr.w, dr.h) * scale_);
        // Chaque couche en aperçu réduit, puis sa partie en pleine résolution à la place de l'aperçu
        const auto layer = [&](const QImage& whole, const QImage& detail, double opacity) {
            p.setOpacity(opacity);
            if (detail.isNull()) {
                p.drawImage(target, whole);
            } else {
                p.save();
                p.setClipRegion(QRegion(rect()) - detailTarget.toAlignedRect());
                p.drawImage(target, whole);
                p.restore();
                p.drawImage(detailTarget, detail);
            }
            p.setOpacity(1);
        };
        // Devant : l'image, puis l'arrière-plan dosé ; Derrière : l'image dosée sur l'arrière-plan ; Fusionné : les deux
        const bool back = dlg_->showBackdrop() && !dlg_->backdrop().isNull();
        const double k = dlg_->backdropOpacity();
        if (back && dlg_->backdropMode() == 1) layer(dlg_->backdrop(), dlg_->backdropDetail(), 1);
        if (dlg_->showImage()) layer(img, dlg_->detail(), !back || dlg_->backdropMode() == 0 ? 1 : dlg_->backdropMode() == 1 ? k : 1 - k);
        if (back && dlg_->backdropMode() != 1) layer(dlg_->backdrop(), dlg_->backdropDetail(), k);
        if (dlg_->showMask()) {
            const QImage& m = dlg_->maskImage();
            if (!m.isNull()) {
                // Chaque nœud du champ couvre un pas autour de son centre
                const double cell = dlg_->field().cell();
                const img::Rect b = dlg_->field().bounds();
                const QRectF mt(toView(QPointF(b.x + 0.5 - cell / 2, b.y + 0.5 - cell / 2)), QSizeF(m.width() * cell, m.height() * cell) * scale_);
                p.save();
                p.setClipRect(target);
                p.setRenderHint(QPainter::SmoothPixmapTransform, true);
                p.drawImage(mt, m);
                p.restore();
            }
        }
        if (dlg_->showMesh()) paintMesh(p, target);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(Qt::NoBrush);
        if (lasso_.size() > 1) {
            QPolygonF line;
            for (const auto& pt : lasso_) line << toView(QPointF(pt[0], pt[1]));
            p.setPen(QPen(QColor(0, 0, 0, 160), 3));
            p.drawPolyline(line);
            p.setPen(QPen(lassoFreeze_ ? QColor(255, 80, 80) : QColor(Qt::white), 1));
            p.drawPolyline(line);
        }
        // Contour de la forme ; il reste en place pendant son redimensionnement
        const LiquifyUiTool t = dlg_->tool();
        const bool resizing = gesture_ == Gesture::Resize;
        if (resizing || (underMouse() && !space_ && gesture_ != Gesture::Pan && brushTool(t))) {
            const double r = dlg_->brushSize() / 2 * scale_;
            const QPointF c = resizing ? pressAt_ : mouse_;
            p.setPen(QPen(QColor(0, 0, 0, 160), 3));
            p.drawEllipse(c, r, r);
            p.setPen(QPen(Qt::white, 1));
            p.drawEllipse(c, r, r);
            if (resizing) {
                const QString text = LiquifyDialog::tr("Taille : %1 px   Densité : %2 %").arg(QLocale().toString(qRound(dlg_->brushSize()))).arg(qRound(dlg_->brushDensity()));
                QRectF box = QRectF(fontMetrics().boundingRect(text)).adjusted(-8, -4, 8, 4);
                box.moveCenter(c);
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(0, 0, 0, 190));
                p.drawRoundedRect(box, 4, 4);
                p.setPen(Qt::white);
                p.drawText(box, Qt::AlignCenter, text);
            }
        }
    }
    static bool brushTool(LiquifyUiTool t)
    {
        return t != LiquifyUiTool::Hand && t != LiquifyUiTool::Zoom && t != LiquifyUiTool::Face && t != LiquifyUiTool::Lasso;
    }
    // Pixels du document visibles dans la vue
    img::Rect visiblePart() const
    {
        const QRectF r = QRectF(toDoc(QPointF(0, 0)), toDoc(QPointF(width(), height()))) & QRectF(QPointF(0, 0), docSize());
        if (r.isEmpty()) return {};
        const QRect a = r.toAlignedRect();
        return {a.x(), a.y(), a.width(), a.height()};
    }
    void paintMesh(QPainter& p, const QRectF& target)
    {
        const img::LiquifyField& f = dlg_->field();
        const img::Rect b = f.bounds();
        const double step = dlg_->meshStep();
        p.save();
        p.setClipRect(target.adjusted(-1, -1, 1, 1));
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(dlg_->meshColor(), 1));
        // Le maillage suit le contenu : un point p de l'image est montré en p − d(p) (premier ordre)
        const auto moved = [&](double x, double y) {
            const auto d = f.sample(x, y);
            return toView(QPointF(x - d[0], y - d[1]));
        };
        const double sub = std::max(step / 8, 2.0);
        for (int n = 0; n * step <= b.h + 1e-6; ++n) {
            const double y = b.y + n * step;
            QPainterPath path(moved(b.x, y));
            for (double x = b.x + sub; x < b.right() + sub; x += sub) path.lineTo(moved(std::min<double>(x, b.right()), y));
            p.drawPath(path);
        }
        for (int n = 0; n * step <= b.w + 1e-6; ++n) {
            const double x = b.x + n * step;
            QPainterPath path(moved(x, b.y));
            for (double y = b.y + sub; y < b.bottom() + sub; y += sub) path.lineTo(moved(x, std::min<double>(y, b.bottom())));
            p.drawPath(path);
        }
        p.restore();
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        mouse_ = e->position();
        if (gesture_ != Gesture::None) return; // un second bouton n'interrompt pas le geste
        const LiquifyUiTool t = dlg_->tool();
        const Qt::KeyboardModifiers m = e->modifiers();
        const bool left = e->button() == Qt::LeftButton, ctrl = m & Qt::ControlModifier, alt = m & Qt::AltModifier;
        pressAt_ = panFrom_ = e->position();
        button_ = e->button();
        // Espace : la main ; avec Ctrl ou Alt, zoom avant ou arrière le temps du geste
        if ((left && space_ && (ctrl || alt)) || (left && !space_ && t == LiquifyUiTool::Zoom)) {
            gesture_ = Gesture::Zoom;
            zoomOut_ = alt;
            scrubbing_ = false;
            zoomFrom_ = shownZoom();
        } else if (e->button() == Qt::MiddleButton || (left && (space_ || t == LiquifyUiTool::Hand))) {
            gesture_ = Gesture::Pan;
        } else if (brushTool(t) && alt && (e->button() == Qt::RightButton || (left && ctrl))) {
            // Redimensionner la forme : Alt + glisser du bouton droit, ou Ctrl + Alt + glisser
            gesture_ = Gesture::Resize;
            resizeSize_ = dlg_->brushSize();
            resizeDensity_ = dlg_->brushDensity();
        } else if (left && t == LiquifyUiTool::Lasso) {
            gesture_ = Gesture::Lasso;
            lassoFreeze_ = !alt;
            const QPointF d = toDoc(e->position());
            lasso_ = {{d.x(), d.y()}};
        } else if (left && brushTool(t)) {
            gesture_ = Gesture::Stroke;
            const double pressure = dlg_->useStylus() ? pressureOf(e) : 1.0;
            if ((m & Qt::ShiftModifier) && hasLast_) {
                // Maj : ligne droite depuis le dernier point
                dlg_->strokeStart(lastDoc_, pressure, alt);
                dlg_->strokeTo(toDoc(e->position()), pressure);
            } else {
                dlg_->strokeStart(toDoc(e->position()), pressure, alt);
            }
            hold_.start();
        }
        updateCursor();
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        const QPointF before = mouse_;
        mouse_ = e->position();
        switch (gesture_) {
        case Gesture::Pan:
            panBy(e->position() - panFrom_);
            panFrom_ = e->position();
            return;
        case Gesture::Zoom: {
            const double dx = e->position().x() - pressAt_.x();
            if (!scrubbing_ && QLineF(e->position(), pressAt_).length() < 4) return; // un clic tremblé reste un clic
            scrubbing_ = true;
            zoomTo(zoomFrom_ * std::pow(2.0, dx / 150.0), pressAt_);
            return;
        }
        case Gesture::Resize: {
            const QPointF d = e->position() - pressAt_;
            dlg_->setBrushSize(std::clamp(std::round(resizeSize_ + 2 * d.x() / scale_), 1.0, 15000.0));
            dlg_->setBrushDensity(std::clamp(std::round(resizeDensity_ + d.y() / 200 * 100), 0.0, 100.0));
            update();
            return;
        }
        case Gesture::Lasso: {
            const QPointF d = toDoc(e->position());
            lasso_.push_back({d.x(), d.y()});
            update();
            return;
        }
        case Gesture::Stroke: dlg_->strokeTo(toDoc(e->position()), dlg_->useStylus() ? pressureOf(e) : 1.0); break;
        case Gesture::None: break;
        }
        const double r = dlg_->brushSize() / 2 * scale_ + 4;
        update(QRectF(before - QPointF(r, r), QSizeF(2 * r, 2 * r)).toAlignedRect().united(QRectF(mouse_ - QPointF(r, r), QSizeF(2 * r, 2 * r)).toAlignedRect()));
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (gesture_ == Gesture::None || e->button() != button_) return;
        hold_.stop();
        const Gesture g = std::exchange(gesture_, Gesture::None);
        if (g == Gesture::Zoom && !scrubbing_) {
            zoomStep(!zoomOut_, pressAt_);
        } else if (g == Gesture::Lasso) {
            const auto points = std::exchange(lasso_, {});
            dlg_->lasso(points, lassoFreeze_);
        } else if (g == Gesture::Stroke) {
            lastDoc_ = toDoc(e->position());
            hasLast_ = true;
            dlg_->strokeEnd();
        }
        updateCursor();
    }
    void wheelEvent(QWheelEvent* e) override
    {
        e->accept();
        QPointF pan;
        const double factor = fullwindow::wheel(e, wheelZooms_, pan);
        if (factor != 1) zoomTo(shownZoom() * factor, e->position());
        else if (!pan.isNull()) panBy(pan);
    }
    void enterEvent(QEnterEvent* e) override
    {
        mouse_ = e->position(); // une boîte ouverte sous le pointeur : le contour est déjà à sa place
        // Les touches des outils et Espace agissent dès que le pointeur est sur l'image, sauf pendant une saisie
        if (QWidget* f = window()->focusWidget(); !f || !(qobject_cast<QAbstractSpinBox*>(f) || f->inherits("QLineEdit"))) setFocus();
        update();
    }
    void leaveEvent(QEvent*) override { update(); }

private:
    enum class Gesture { None, Pan, Zoom, Resize, Lasso, Stroke };
    static double pressureOf(const QMouseEvent* e)
    {
        const auto& pts = e->points();
        if (pts.isEmpty() || e->pointerType() != QPointingDevice::PointerType::Pen) return 1.0;
        return std::clamp(pts.first().pressure(), 0.0, 1.0);
    }

    LiquifyDialog* dlg_;
    bool wheelZooms_;
    double scale_ = 1;
    QPointF origin_;
    bool fitted_ = true, space_ = false, hasLast_ = false;
    Gesture gesture_ = Gesture::None;
    Qt::MouseButton button_ = Qt::NoButton;
    bool zoomOut_ = false, scrubbing_ = false, lassoFreeze_ = true;
    double zoomFrom_ = 1, resizeSize_ = 100, resizeDensity_ = 50;
    std::vector<std::array<double, 2>> lasso_;
    QPointF panFrom_, pressAt_, mouse_, lastDoc_;
    QTimer hold_, settle_;
};

LiquifyDialog* currentLiquifyDialog() { return gCurrent; }

LiquifyDialog::LiquifyDialog(QWidget* parent, Session* session) : QDialog(parent), session_(session)
{
    gCurrent = this;
    setWindowTitle(tr("Fluidité"));
    setObjectName(QStringLiteral("liquifyDialog"));
    bounds_ = session->doc().bounds();
    if (const auto target = session->filterInput()) input_ = *target;
    std::optional<img::LiquifyMesh> saved;
    if (const auto values = session->editedFilterValues()) saved = recordedMesh(*values);
    if (saved) {
        // Le maillage reste où l'objet l'a emmené, étendu à toute l'image
        const auto [dx, dy] = img::filterMove(*session->editedFilterValues());
        const img::LiquifyField moved = saved->field.movedBy(dx, dy);
        if (img::workableFrame(moved.bounds().united(bounds_), bounds_)) {
            field_ = moved.covering(bounds_);
            bounds_ = field_.bounds();
            edited_ = true;
        }
    }
    if (!edited_) { // sinon, un maillage démesuré est étiré sur l'image (restoreState)
        field_ = img::LiquifyField(bounds_, img::LiquifyField::autoCell(bounds_));
    }

    // Le calque cible, réduit à 4 Mpx au plus pour l'aperçu
    {
        const img::Plane* target = &input_;
        std::vector<uint8_t> full(static_cast<size_t>(bounds_.w) * static_cast<size_t>(bounds_.h) * 4);
        target->pixels.readRect(bounds_.translated(-target->x, -target->y), full.data(), static_cast<std::ptrdiff_t>(bounds_.w) * 4);
        proxyScale_ = std::min(1.0, std::sqrt(4'000'000.0 / (static_cast<double>(bounds_.w) * bounds_.h)));
        pw_ = std::max(1, static_cast<int>(std::lround(bounds_.w * proxyScale_)));
        ph_ = std::max(1, static_cast<int>(std::lround(bounds_.h * proxyScale_)));
        if (pw_ == bounds_.w && ph_ == bounds_.h) {
            proxyScale_ = 1;
            source_ = std::move(full);
        } else {
            // Moyenne des pixels couverts par chaque pixel réduit
            proxyScale_ = static_cast<double>(pw_) / bounds_.w;
            source_.assign(static_cast<size_t>(pw_) * static_cast<size_t>(ph_) * 4, 0);
            for (int y = 0; y < ph_; ++y) {
                const int y0 = y * bounds_.h / ph_, y1 = std::max(y0 + 1, (y + 1) * bounds_.h / ph_);
                for (int x = 0; x < pw_; ++x) {
                    const int x0 = x * bounds_.w / pw_, x1 = std::max(x0 + 1, (x + 1) * bounds_.w / pw_);
                    unsigned acc[4] = {0, 0, 0, 0};
                    for (int yy = y0; yy < y1; ++yy)
                        for (int xx = x0; xx < x1; ++xx)
                            for (int c = 0; c < 4; ++c) acc[c] += full[(static_cast<size_t>(yy) * static_cast<size_t>(bounds_.w) + static_cast<size_t>(xx)) * 4 + static_cast<size_t>(c)];
                    const unsigned n = static_cast<unsigned>((y1 - y0) * (x1 - x0));
                    for (int c = 0; c < 4; ++c) source_[(static_cast<size_t>(y) * static_cast<size_t>(pw_) + static_cast<size_t>(x)) * 4 + static_cast<size_t>(c)] = static_cast<uint8_t>((acc[c] + n / 2) / n);
                }
            }
            full_ = std::move(full);
        }
        shown_ = source_;
        image_ = QImage(shown_.data(), pw_, ph_, pw_ * 4, QImage::Format_RGBA8888_Premultiplied);
    }

    // Une sélection protège ce qui est hors d'elle (masque de blocage de départ)
    const img::Mask& sel = session->doc().selection();
    if (!sel.empty() && !edited_) field_.combineFreeze([&sel](double x, double y) { return 1.0f - sel.at(static_cast<int>(x), static_cast<int>(y)) / 255.0f; }, 0);

    QSettings st;
    st.beginGroup(QStringLiteral("liquify"));

    // Colonne des outils : groupes de PhotoCraft, séparés après Lissage, Décalage à gauche, Lasso et Visage
    auto* strip = new QVBoxLayout;
    strip->setContentsMargins(6, 6, 0, 6);
    strip->setSpacing(2);
    tools_ = new QButtonGroup(this);
    struct ToolDef {
        LiquifyUiTool tool;
        const char* name;
        const char* icon;
        const char* key;
        const char* object;
        const char* help;
    };
    const ToolDef defs[] = {
        {LiquifyUiTool::ForwardWarp, QT_TR_NOOP("Outil Déformation avant"), "pointer", "W", "liquifyForwardWarp",
         QT_TR_NOOP("Glissez pour pousser les pixels ; Maj trace une ligne droite.")},
        {LiquifyUiTool::Reconstruct, QT_TR_NOOP("Outil Reconstruction"), "undo-2", "R", "liquifyReconstructTool",
         QT_TR_NOOP("Glissez ou maintenez pour ramener l'image à son état d'origine.")},
        {LiquifyUiTool::Smooth, QT_TR_NOOP("Outil Lissage"), "spline", "E", "liquifySmooth", QT_TR_NOOP("Glissez ou maintenez pour adoucir la déformation.")},
        {LiquifyUiTool::Twirl, QT_TR_NOOP("Outil Tourbillon horaire"), "rotate-cw", "C", "liquifyTwirl",
         QT_TR_NOOP("Maintenez pour faire tourner les pixels ; Alt inverse le sens.")},
        {LiquifyUiTool::TwirlCcw, QT_TR_NOOP("Outil Tourbillon antihoraire"), "rotate-ccw", "", "liquifyTwirlCcw",
         QT_TR_NOOP("Maintenez pour faire tourner les pixels ; Alt inverse le sens.")},
        {LiquifyUiTool::Pucker, QT_TR_NOOP("Outil Contraction"), "circle-dot", "S", "liquifyPucker",
         QT_TR_NOOP("Maintenez pour resserrer les pixels vers le centre ; Alt les écarte.")},
        {LiquifyUiTool::Bloat, QT_TR_NOOP("Outil Dilatation"), "circle", "B", "liquifyBloat",
         QT_TR_NOOP("Maintenez pour écarter les pixels du centre ; Alt les resserre.")},
        {LiquifyUiTool::PushLeft, QT_TR_NOOP("Outil Décalage à gauche"), "arrow-left-right", "O", "liquifyPushLeft",
         QT_TR_NOOP("Glissez pour décaler les pixels à gauche du trait ; Alt les décale à droite.")},
        {LiquifyUiTool::Freeze, QT_TR_NOOP("Outil Masque de blocage"), "lock", "F", "liquifyFreeze", QT_TR_NOOP("Peignez les zones à protéger ; Alt les libère.")},
        {LiquifyUiTool::Thaw, QT_TR_NOOP("Outil Masque de libération"), "eraser", "D", "liquifyThaw", QT_TR_NOOP("Peignez les zones à libérer ; Alt les bloque.")},
        {LiquifyUiTool::Lasso, QT_TR_NOOP("Outil Lasso de blocage"), "lasso", "L", "liquifyLasso",
         QT_TR_NOOP("Entourez une zone pour la bloquer ; Alt la libère.")},
        {LiquifyUiTool::Face, QT_TR_NOOP("Outil Visage"), "user", "A", "liquifyFace", QT_TR_NOOP("La reconnaissance des visages n'est pas encore disponible.")},
        {LiquifyUiTool::Hand, QT_TR_NOOP("Outil Main"), "hand", "H", "liquifyHand", QT_TR_NOOP("Glissez pour déplacer la vue ; Espace donne cet outil le temps d'un geste.")},
        {LiquifyUiTool::Zoom, QT_TR_NOOP("Outil Zoom"), "zoom-in", "Z", "liquifyZoom",
         QT_TR_NOOP("Cliquez pour agrandir, Alt pour réduire, glissez pour un zoom continu.")},
    };
    for (const ToolDef& d : defs) {
        auto* b = new QToolButton;
        b->setObjectName(QString::fromLatin1(d.object));
        b->setIcon(icons::get(QString::fromLatin1(d.icon)));
        b->setIconSize(QSize(18, 18));
        b->setCheckable(true);
        b->setAutoRaise(true);
        const QString name = *d.key ? QStringLiteral("%1 (%2)").arg(tr(d.name), QString::fromLatin1(d.key)) : tr(d.name);
        b->setToolTip(name + u'\n' + tr(d.help));
        b->setAccessibleName(tr(d.name));
        // Fluidité de visage : il faut reconnaître les visages ; pas encore fait
        if (d.tool == LiquifyUiTool::Face) b->setEnabled(false);
        tools_->addButton(b, static_cast<int>(d.tool));
        strip->addWidget(b);
        if (d.tool == LiquifyUiTool::Smooth || d.tool == LiquifyUiTool::PushLeft || d.tool == LiquifyUiTool::Lasso || d.tool == LiquifyUiTool::Face) strip->addSpacing(8);
    }
    strip->addStretch();
    tools_->button(0)->setChecked(true);
    connect(tools_, &QButtonGroup::idClicked, this, [this](int id) { setTool(static_cast<LiquifyUiTool>(id)); });

    view_ = new LiquifyView(this);

    // Panneau Propriétés
    auto* props = new QWidget;
    auto* pv = new QVBoxLayout(props);
    pv->setContentsMargins(6, 0, 6, 0);
    const auto spin = [&](const char* object, double min, double max, double value) {
        auto* s = new QDoubleSpinBox;
        s->setObjectName(QString::fromLatin1(object));
        s->setRange(min, max);
        s->setDecimals(0);
        s->setValue(value);
        return s;
    };
    // Curseur et champ d'un réglage ; le curseur de la taille s'arrête à 3000, le champ va plus loin (PhotoCraft)
    const auto slide = [](QDoubleSpinBox* box, int min, int max) {
        auto* w = new QWidget;
        auto* row = new QHBoxLayout(w);
        row->setContentsMargins(0, 0, 0, 0);
        auto* bar = new ScaledSlider(trackScaleFor(min, max));
        bar->setObjectName(box->objectName() + QStringLiteral("Slider"));
        bar->setRange(min, max);
        bar->setValue(qRound(box->value()));
        bar->setMinimumWidth(110);
        row->addWidget(bar, 1);
        row->addWidget(box);
        connect(bar, &QSlider::valueChanged, box, [box](int v) { box->setValue(v); });
        connect(box, &QDoubleSpinBox::valueChanged, bar, [bar](double v) {
            const QSignalBlocker quiet(bar);
            bar->setValue(qRound(v));
        });
        return w;
    };
    {
        auto* g = new QGroupBox(tr("Options de la forme"));
        auto* f = new QFormLayout(g);
        size_ = spin("liquifySize", 1, 15000, st.value(QStringLiteral("size"), 100).toDouble());
        density_ = spin("liquifyDensity", 0, 100, st.value(QStringLiteral("density"), 50).toDouble());
        pressure_ = spin("liquifyPressure", 0, 100, st.value(QStringLiteral("pressure"), 100).toDouble());
        size_->setSuffix(QStringLiteral(" px"));
        rate_ = spin("liquifyRate", 0, 100, st.value(QStringLiteral("rate"), 80).toDouble());
        f->addRow(tr("Taille :"), slide(size_, 1, 3000));
        f->addRow(tr("Densité :"), slide(density_, 0, 100));
        f->addRow(tr("Pression :"), slide(pressure_, 0, 100));
        f->addRow(tr("Vitesse :"), slide(rate_, 0, 100));
        stylus_ = new QCheckBox(tr("Pression du stylet"));
        stylus_->setObjectName(QStringLiteral("liquifyStylus"));
        stylus_->setChecked(st.value(QStringLiteral("stylus"), false).toBool());
        pin_ = new QCheckBox(tr("Verrouiller les bords"));
        pin_->setObjectName(QStringLiteral("liquifyPinEdges"));
        pin_->setChecked(st.value(QStringLiteral("pinEdges"), false).toBool() || session->filterKeepsAlpha());
        // Une cible sans transparence (arrière-plan, masque…) garde ses bords
        pin_->setEnabled(!session->filterKeepsAlpha());
        connect(pin_, &QCheckBox::toggled, this, [this] { refresh({}); });
        f->addRow(stylus_);
        f->addRow(pin_);
        pv->addWidget(g);
    }
    {
        // Quantité, Reconstruire et Restaurer tout dans le panneau même (PhotoCraft)
        auto* g = new QGroupBox(tr("Options de reconstruction de la forme"));
        auto* f = new QFormLayout(g);
        amount_ = new QSpinBox;
        amount_->setObjectName(QStringLiteral("liquifyReconstructAmount"));
        amount_->setRange(0, 100);
        amount_->setSuffix(QStringLiteral(" %"));
        amount_->setValue(st.value(QStringLiteral("reconstruct"), 100).toInt());
        auto* bar = new QSlider(Qt::Horizontal);
        bar->setRange(0, 100);
        bar->setValue(amount_->value());
        connect(bar, &QSlider::valueChanged, amount_, &QSpinBox::setValue);
        connect(amount_, &QSpinBox::valueChanged, bar, &QSlider::setValue);
        auto* quantity = new QHBoxLayout;
        quantity->addWidget(bar, 1);
        quantity->addWidget(amount_);
        f->addRow(tr("Quantité :"), quantity);
        auto* rec = new QPushButton(tr("Reconstruire"));
        rec->setObjectName(QStringLiteral("liquifyReconstruct"));
        auto* restore = new QPushButton(tr("Restaurer tout"));
        restore->setObjectName(QStringLiteral("liquifyRestoreAll"));
        auto* row = new QHBoxLayout;
        row->addWidget(rec);
        row->addWidget(restore);
        f->addRow(row);
        connect(rec, &QPushButton::clicked, this, [this] {
            if (field_.identity() || amount_->value() == 0) return;
            pushUndo();
            field_.reconstructAll(amount_->value());
            refresh({});
        });
        connect(restore, &QPushButton::clicked, this, [this] {
            if (field_.identity()) return;
            pushUndo();
            field_.restoreAll();
            refresh({});
        });
        pv->addWidget(g);
    }
    {
        // Fluidité de visage : présente et grisée (reconnaissance des visages pas encore faite)
        auto* g = new QGroupBox(tr("Fluidité de visage"));
        auto* f = new QFormLayout(g);
        auto* face = new QComboBox;
        face->addItem(tr("Aucun visage détecté"));
        f->addRow(tr("Sélectionner un visage :"), face);
        auto* reset = new QPushButton(tr("Réinitialiser"));
        auto* all = new QPushButton(tr("Tous"));
        auto* row = new QHBoxLayout;
        row->addWidget(reset);
        row->addWidget(all);
        f->addRow(row);
        g->setEnabled(false);
        pv->addWidget(g);
    }
    {
        auto* g = new QGroupBox(tr("Options de chargement du maillage"));
        auto* v = new QVBoxLayout(g);
        auto* load = new QPushButton(tr("Charger le maillage..."));
        load->setObjectName(QStringLiteral("liquifyLoadMesh"));
        loadLast_ = new QPushButton(tr("Charger le dernier maillage"));
        loadLast_->setObjectName(QStringLiteral("liquifyLoadLastMesh"));
        loadLast_->setEnabled(lastMesh().has_value());
        auto* save = new QPushButton(tr("Enregistrer le maillage..."));
        save->setObjectName(QStringLiteral("liquifySaveMesh"));
        v->addWidget(load);
        v->addWidget(loadLast_);
        v->addWidget(save);
        connect(load, &QPushButton::clicked, this, [this] {
            const QString file = QFileDialog::getOpenFileName(this, tr("Charger le maillage"), {}, tr("Maillage (*.msh)"));
            if (!file.isEmpty()) loadMesh(file);
        });
        connect(loadLast_, &QPushButton::clicked, this, [this] {
            if (lastMesh()) setMesh(*lastMesh());
        });
        connect(save, &QPushButton::clicked, this, [this] { saveMesh(); });
        pv->addWidget(g);
    }
    {
        auto* g = new QGroupBox(tr("Options du masque"));
        auto* v = new QVBoxLayout(g);
        auto* modes = new QHBoxLayout;
        const char* names[] = {QT_TR_NOOP("Remplacer la sélection"), QT_TR_NOOP("Ajouter à la sélection"), QT_TR_NOOP("Soustraire de la sélection"),
                               QT_TR_NOOP("Intersection avec la sélection"), QT_TR_NOOP("Inverser la sélection")};
        const char* iconNames[] = {"square", "square-plus", "square-minus", "squares-intersect", "squares-exclude"};
        const img::Layer* layer = session->doc().activeLayer();
        const bool hasSel = !session->doc().selection().empty();
        const bool hasMask = layer && layer->mask && !session->editingMask();
        for (int m = 0; m < 5; ++m) {
            auto* b = new QToolButton;
            b->setObjectName(QStringLiteral("liquifyMaskMode%1").arg(m));
            b->setIcon(icons::get(QString::fromLatin1(iconNames[m])));
            b->setToolTip(tr(names[m]));
            b->setPopupMode(QToolButton::InstantPopup);
            auto* menu = new QMenu(b);
            QAction* a0 = menu->addAction(tr("Sélection"), this, [this, m] { maskFrom(m, 0); });
            a0->setEnabled(hasSel);
            menu->addAction(tr("Transparence de calque"), this, [this, m] { maskFrom(m, 1); });
            QAction* a2 = menu->addAction(tr("Masque de fusion"), this, [this, m] { maskFrom(m, 2); });
            a2->setEnabled(hasMask);
            b->setMenu(menu);
            modes->addWidget(b);
        }
        modes->addStretch();
        v->addLayout(modes);
        auto* row = new QHBoxLayout;
        auto* none = new QPushButton(tr("Aucun"));
        none->setObjectName(QStringLiteral("liquifyMaskNone"));
        auto* all = new QPushButton(tr("Masquer tout"));
        all->setObjectName(QStringLiteral("liquifyMaskAll"));
        auto* inv = new QPushButton(tr("Inverser tout"));
        inv->setObjectName(QStringLiteral("liquifyMaskInvert"));
        row->addWidget(none);
        row->addWidget(all);
        row->addWidget(inv);
        v->addLayout(row);
        inv->setToolTip(tr("Inverse le masque de blocage (Ctrl+I)"));
        none->setToolTip(tr("Efface le masque de blocage (Ctrl+D)"));
        connect(none, &QPushButton::clicked, this, [this] { maskOp(&img::LiquifyField::thawAll); });
        connect(all, &QPushButton::clicked, this, [this] { maskOp(&img::LiquifyField::freezeAll); });
        connect(inv, &QPushButton::clicked, this, [this] { maskOp(&img::LiquifyField::invertFreeze); });
        pv->addWidget(g);
    }
    {
        auto* g = new QGroupBox(tr("Options d'affichage"));
        auto* f = new QFormLayout(g);
        auto* guides = new QCheckBox(tr("Afficher les repères"));
        guides->setEnabled(false); // repères de la fenêtre : pas encore montrés dans la boîte
        auto* faceOverlay = new QCheckBox(tr("Afficher l'incrustation de visage"));
        faceOverlay->setEnabled(false);
        showImage_ = new QCheckBox(tr("Afficher l'image"));
        showImage_->setObjectName(QStringLiteral("liquifyShowImage"));
        showImage_->setChecked(true);
        showMesh_ = new QCheckBox(tr("Afficher le maillage"));
        showMesh_->setObjectName(QStringLiteral("liquifyShowMesh"));
        showMesh_->setChecked(st.value(QStringLiteral("showMesh"), false).toBool());
        meshSize_ = new QComboBox;
        meshSize_->setObjectName(QStringLiteral("liquifyMeshSize"));
        meshSize_->addItems({tr("Petit"), tr("Moyen"), tr("Grand")});
        meshSize_->setCurrentIndex(st.value(QStringLiteral("meshSize"), 1).toInt());
        meshColor_ = new QComboBox;
        meshColor_->setObjectName(QStringLiteral("liquifyMeshColor"));
        maskColor_ = new QComboBox;
        maskColor_->setObjectName(QStringLiteral("liquifyMaskColor"));
        for (const NamedColor& c : kColors) {
            meshColor_->addItem(tr(c.name));
            maskColor_->addItem(tr(c.name));
        }
        meshColor_->setCurrentIndex(st.value(QStringLiteral("meshColor"), 6).toInt());
        maskColor_->setCurrentIndex(st.value(QStringLiteral("maskColor"), 0).toInt());
        showMask_ = new QCheckBox(tr("Afficher le masque"));
        showMask_->setObjectName(QStringLiteral("liquifyShowMask"));
        showMask_->setChecked(st.value(QStringLiteral("showMask"), true).toBool());
        showMask_->setToolTip(tr("Affiche ou masque le masque de blocage (Ctrl+H)"));
        showBackdrop_ = new QCheckBox(tr("Afficher l'arrière-plan"));
        showBackdrop_->setObjectName(QStringLiteral("liquifyShowBackdrop"));
        showBackdrop_->setChecked(st.value(QStringLiteral("showBackdrop"), false).toBool());
        backdropUse_ = new QComboBox;
        backdropUse_->setObjectName(QStringLiteral("liquifyBackdropUse"));
        backdropUse_->addItem(tr("Tous les calques"));
        const img::Document& doc = session->doc();
        for (int i = doc.layerCount() - 1; i >= 0; --i) {
            backdropUse_->addItem(QString::fromStdString(doc.layer(i).name));
            backdropLayers_.push_back(i);
            if (gBackdropLayer && doc.layer(i).uid == gBackdropLayer) backdropUse_->setCurrentIndex(backdropUse_->count() - 1);
        }
        backdropMode_ = new QComboBox;
        backdropMode_->setObjectName(QStringLiteral("liquifyBackdropMode"));
        backdropMode_->addItems({tr("Devant"), tr("Derrière"), tr("Fusionné")});
        backdropMode_->setCurrentIndex(st.value(QStringLiteral("backdropMode"), 0).toInt());
        backdropOpacity_ = new QSpinBox;
        backdropOpacity_->setObjectName(QStringLiteral("liquifyBackdropOpacity"));
        backdropOpacity_->setRange(0, 100);
        backdropOpacity_->setSuffix(QStringLiteral(" %"));
        backdropOpacity_->setValue(st.value(QStringLiteral("backdropOpacity"), 50).toInt());
        f->addRow(guides);
        f->addRow(faceOverlay);
        f->addRow(showImage_);
        f->addRow(showMesh_);
        f->addRow(tr("Taille du maillage :"), meshSize_);
        f->addRow(tr("Couleur du maillage :"), meshColor_);
        f->addRow(showMask_);
        f->addRow(tr("Couleur du masque :"), maskColor_);
        f->addRow(showBackdrop_);
        f->addRow(tr("Utiliser :"), backdropUse_);
        f->addRow(tr("Mode :"), backdropMode_);
        f->addRow(tr("Opacité :"), backdropOpacity_);
        // Utiliser, Mode et Opacité : seulement quand l'arrière-plan est affiché
        const auto rows = [this, f](bool on) {
            for (QWidget* w : std::initializer_list<QWidget*>{backdropUse_, backdropMode_, backdropOpacity_}) f->setRowVisible(w, on);
        };
        connect(showBackdrop_, &QCheckBox::toggled, this, rows);
        connect(backdropUse_, &QComboBox::currentIndexChanged, this, [this] {
            backdropDetail_ = {};
            view_->viewMoved();
        });
        connect(showBackdrop_, &QCheckBox::toggled, this, [this] { view_->viewMoved(); });
        rows(showBackdrop_->isChecked());
        for (QCheckBox* c : {showImage_, showMesh_, showMask_, showBackdrop_}) connect(c, &QCheckBox::toggled, view_, qOverload<>(&QWidget::update));
        for (QComboBox* c : {meshSize_, meshColor_, backdropUse_, backdropMode_}) connect(c, &QComboBox::currentIndexChanged, view_, qOverload<>(&QWidget::update));
        connect(maskColor_, &QComboBox::currentIndexChanged, this, [this] {
            maskDirty_ = true;
            view_->update();
        });
        connect(backdropOpacity_, &QSpinBox::valueChanged, view_, qOverload<>(&QWidget::update));
        pv->addWidget(g);
    }
    pv->addStretch();
    auto* scroll = new QScrollArea;
    scroll->setWidget(props);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setMinimumWidth(props->sizeHint().width() + 20);

    // Aperçu, Annuler, OK en bas à droite
    preview_ = new QCheckBox(tr("Aperçu"));
    preview_->setObjectName(QStringLiteral("liquifyPreview"));
    preview_->setChecked(true); // à chaque ouverture
    preview_->setToolTip(tr("Montre l'image déformée ou l'image d'origine (P)"));
    connect(preview_, &QCheckBox::toggled, this, [this] { refresh({}); });
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* bottom = new QHBoxLayout;
    bottom->addWidget(preview_);
    bottom->addStretch();
    bottom->addWidget(box);

    auto* right = new QVBoxLayout;
    right->setContentsMargins(0, 6, 8, 8);
    right->addWidget(scroll, 1);
    right->addLayout(bottom);
    auto* main = new QHBoxLayout(this);
    main->setContentsMargins(0, 0, 0, 0);
    main->addLayout(strip);
    main->addWidget(view_, 1);
    main->addLayout(right);
    fullwindow::cover(this);
    updateTitle();
    setTool(static_cast<LiquifyUiTool>(st.value(QStringLiteral("tool"), 0).toInt()));
    view_->setFocus();
    for (QAbstractSpinBox* field : findChildren<QAbstractSpinBox*>()) field->installEventFilter(this);
    st.endGroup();

    connect(this, &QDialog::finished, this, [this] {
        QSettings s;
        s.beginGroup(QStringLiteral("liquify"));
        s.setValue(QStringLiteral("size"), size_->value());
        s.setValue(QStringLiteral("density"), density_->value());
        s.setValue(QStringLiteral("pressure"), pressure_->value());
        s.setValue(QStringLiteral("rate"), rate_->value());
        s.setValue(QStringLiteral("stylus"), stylus_->isChecked());
        if (pin_->isEnabled()) s.setValue(QStringLiteral("pinEdges"), pin_->isChecked());
        s.setValue(QStringLiteral("showMesh"), showMesh_->isChecked());
        s.setValue(QStringLiteral("meshSize"), meshSize_->currentIndex());
        s.setValue(QStringLiteral("meshColor"), meshColor_->currentIndex());
        s.setValue(QStringLiteral("maskColor"), maskColor_->currentIndex());
        s.setValue(QStringLiteral("tool"), static_cast<int>(tool_));
        s.setValue(QStringLiteral("reconstruct"), amount_->value());
        s.setValue(QStringLiteral("showMask"), showMask_->isChecked());
        s.setValue(QStringLiteral("showBackdrop"), showBackdrop_->isChecked());
        s.setValue(QStringLiteral("backdropMode"), backdropMode_->currentIndex());
        s.setValue(QStringLiteral("backdropOpacity"), backdropOpacity_->value());
        const int use = backdropUse_->currentIndex();
        gBackdropLayer = use > 0 ? session_->doc().layer(backdropLayers_[static_cast<size_t>(use - 1)]).uid : 0;
    });
}

double LiquifyDialog::meshStep() const
{
    static constexpr double cells[] = {64, 40, 24}; // Petit, Moyen, Grand : cases sur le grand côté du document (PhotoCraft)
    return std::max(bounds_.w, bounds_.h) / cells[std::clamp(meshSize_->currentIndex(), 0, 2)];
}

void LiquifyDialog::setTool(LiquifyUiTool t)
{
    if (t == LiquifyUiTool::Face || !tools_->button(static_cast<int>(t))) return;
    if (t != tool_) view_->cancelGesture();
    tool_ = t;
    if (QAbstractButton* b = tools_->button(static_cast<int>(t))) b->setChecked(true);
    view_->updateCursor();
}

img::LiquifyBrush LiquifyDialog::brush(bool alt) const
{
    img::LiquifyBrush b;
    b.size = size_->value();
    b.density = density_->value();
    b.pressure = pressure_->value();
    b.rate = rate_->value();
    switch (tool_) {
    case LiquifyUiTool::Reconstruct: b.tool = img::LiquifyTool::Reconstruct; break;
    case LiquifyUiTool::Smooth: b.tool = img::LiquifyTool::Smooth; break;
    // Alt : le tourbillon tourne dans l'autre sens, Contraction et Dilatation s'échangent, le blocage libère
    case LiquifyUiTool::Twirl: b.tool = alt ? img::LiquifyTool::TwirlCcw : img::LiquifyTool::TwirlCw; break;
    case LiquifyUiTool::TwirlCcw: b.tool = alt ? img::LiquifyTool::TwirlCw : img::LiquifyTool::TwirlCcw; break;
    case LiquifyUiTool::Pucker: b.tool = alt ? img::LiquifyTool::Bloat : img::LiquifyTool::Pucker; break;
    case LiquifyUiTool::Bloat: b.tool = alt ? img::LiquifyTool::Pucker : img::LiquifyTool::Bloat; break;
    // Alt : Décalage à gauche pousse vers la droite (Photoshop)
    case LiquifyUiTool::PushLeft: b.tool = alt ? img::LiquifyTool::PushRight : img::LiquifyTool::PushLeft; break;
    case LiquifyUiTool::Freeze: b.tool = alt ? img::LiquifyTool::Thaw : img::LiquifyTool::Freeze; break;
    case LiquifyUiTool::Thaw: b.tool = alt ? img::LiquifyTool::Freeze : img::LiquifyTool::Thaw; break;
    default: b.tool = img::LiquifyTool::ForwardWarp; break;
    }
    return b;
}

void LiquifyDialog::pushUndo()
{
    undo_.push_back(field_);
    if (undo_.size() > 30) undo_.pop_front();
    redo_.clear();
}

void LiquifyDialog::undo()
{
    if (view_->cancelGesture()) return;
    if (undo_.empty()) return;
    redo_.push_back(field_);
    setMesh(undo_.back());
    undo_.pop_back();
}

void LiquifyDialog::redo()
{
    if (view_->cancelGesture()) return;
    if (redo_.empty()) return;
    undo_.push_back(field_);
    setMesh(redo_.back());
    redo_.pop_back();
}

void LiquifyDialog::setMesh(const img::LiquifyField& f)
{
    field_ = f;
    fieldReplaced();
}

void LiquifyDialog::fieldReplaced()
{
    maskDirty_ = true;
    refresh({});
}

void LiquifyDialog::strokeStart(QPointF doc, double pressure, bool alt)
{
    redoBefore_ = redo_;
    pushUndo();
    stroking_ = true;
    strokeAlt_ = alt;
    last_ = doc;
    lastPressure_ = pressure;
    const img::Rect dirty = field_.strokeBegin(brush(alt), doc.x(), doc.y(), pressure);
    if (tool_ == LiquifyUiTool::Freeze || tool_ == LiquifyUiTool::Thaw) maskDirty_ = true;
    refresh(dirty);
}

void LiquifyDialog::strokeTo(QPointF doc, double pressure)
{
    if (!stroking_) return;
    const img::Rect dirty = field_.strokeSegment(brush(strokeAlt_), last_.x(), last_.y(), doc.x(), doc.y(), lastPressure_, pressure);
    last_ = doc;
    lastPressure_ = pressure;
    if (tool_ == LiquifyUiTool::Freeze || tool_ == LiquifyUiTool::Thaw) maskDirty_ = true;
    refresh(dirty);
}

void LiquifyDialog::strokeHold()
{
    if (!stroking_) return;
    const img::LiquifyBrush b = brush(strokeAlt_);
    // Seuls les outils qui agissent sur place continuent quand la forme ne bouge pas
    if (b.tool == img::LiquifyTool::ForwardWarp || b.tool == img::LiquifyTool::PushLeft || b.tool == img::LiquifyTool::PushRight) return;
    strokeTo(last_, lastPressure_);
}

void LiquifyDialog::strokeEnd()
{
    stroking_ = false;
    redoBefore_.clear();
}

void LiquifyDialog::strokeCancel()
{
    if (!stroking_) return;
    stroking_ = false;
    setMesh(undo_.back());
    undo_.pop_back();
    redo_ = std::move(redoBefore_);
    redoBefore_.clear();
}

void LiquifyDialog::lasso(const std::vector<std::array<double, 2>>& points, bool freeze)
{
    img::LiquifyField next = field_;
    if (next.lassoFreeze(points, freeze).empty()) return;
    pushUndo();
    field_ = std::move(next);
    maskDirty_ = true;
    view_->update();
}

void LiquifyDialog::maskOp(void (img::LiquifyField::*fn)())
{
    view_->cancelGesture();
    pushUndo();
    (field_.*fn)();
    fieldReplaced();
}

void LiquifyDialog::updateTitle()
{
    const img::Layer* layer = session_->doc().activeLayer();
    setWindowTitle(fullwindow::title(tr("Fluidité"), layer ? QString::fromStdString(layer->name) : QString(), view_->shownZoom()));
}

void LiquifyDialog::reject()
{
    // Échap pendant un geste n'annule que lui
    if (view_->cancelGesture()) return;
    QDialog::reject();
}

void LiquifyDialog::refresh(img::Rect docDirty)
{
    img::Rect region{0, 0, pw_, ph_};
    if (!docDirty.empty()) {
        const int x0 = static_cast<int>(std::floor((docDirty.x - bounds_.x) * proxyScale_)) - 2;
        const int y0 = static_cast<int>(std::floor((docDirty.y - bounds_.y) * proxyScale_)) - 2;
        const int x1 = static_cast<int>(std::ceil((docDirty.right() - bounds_.x) * proxyScale_)) + 2;
        const int y1 = static_cast<int>(std::ceil((docDirty.bottom() - bounds_.y) * proxyScale_)) + 2;
        region = img::Rect{x0, y0, x1 - x0, y1 - y0}.intersected({0, 0, pw_, ph_});
    }
    if (!preview_ || preview_->isChecked())
        img::liquifyPreview(source_.data(), pw_, ph_, proxyScale_, field_, shown_.data(), region, pin_ ? pin_->isChecked() : false);
    else
        shown_ = source_;
    image_ = QImage(shown_.data(), pw_, ph_, pw_ * 4, QImage::Format_RGBA8888_Premultiplied);
    refreshDetail(docDirty);
    if (view_) view_->update();
}

void LiquifyDialog::refreshDetail(img::Rect docDirty)
{
    if (detail_.isNull()) return;
    const img::Rect local = detailRect_.translated(-bounds_.x, -bounds_.y);
    // La marge couvre l'interpolation du champ entre ses nœuds
    const int m = static_cast<int>(field_.cell()) + 2;
    const img::Rect dirty = docDirty.empty() ? local : img::Rect{docDirty.x - bounds_.x - m, docDirty.y - bounds_.y - m, docDirty.w + 2 * m, docDirty.h + 2 * m}.intersected(local);
    if (dirty.empty()) return;
    if (preview_->isChecked()) {
        img::liquifyPreviewPart(full_.data(), bounds_.w, bounds_.h, 1, field_, part_.data(), local, dirty, pin_->isChecked());
    } else {
        for (int y = dirty.y; y < dirty.bottom(); ++y)
            std::copy_n(full_.data() + (static_cast<size_t>(y) * static_cast<size_t>(bounds_.w) + static_cast<size_t>(dirty.x)) * 4, static_cast<size_t>(dirty.w) * 4,
                        part_.data() + (static_cast<size_t>(y - local.y) * static_cast<size_t>(local.w) + static_cast<size_t>(dirty.x - local.x)) * 4);
    }
}

void LiquifyDialog::dropDetail()
{
    detail_ = backdropDetail_ = {};
    detailRect_ = {};
}

void LiquifyDialog::computeDetail(img::Rect part)
{
    part = part.intersected(bounds_);
    if (full_.empty() || part.empty()) return dropDetail();
    if (part.x != detailRect_.x || part.y != detailRect_.y || part.w != detailRect_.w || part.h != detailRect_.h || detail_.isNull()) {
        backdropDetail_ = {};
        detail_ = {};
        detailRect_ = part;
        part_.assign(static_cast<size_t>(part.w) * static_cast<size_t>(part.h) * 4, 0);
        detail_ = QImage(part_.data(), part.w, part.h, part.w * 4, QImage::Format_RGBA8888_Premultiplied);
        refreshDetail({});
    }
    if (showBackdrop() && backdropDetail_.isNull()) {
        composeBackdrop();
        backdropDetail_ = QImage(part.w, part.h, QImage::Format_RGBA8888_Premultiplied);
        backdropDoc_->composite(part, backdropDetail_.bits(), backdropDetail_.bytesPerLine());
    }
    view_->update();
}

const QImage& LiquifyDialog::maskImage()
{
    if (!maskDirty_) return mask_;
    maskDirty_ = false;
    const auto& fr = field_.freeze();
    if (std::none_of(fr.begin(), fr.end(), [](float f) { return f > 0; })) {
        mask_ = QImage();
        return mask_;
    }
    mask_ = QImage(field_.width(), field_.height(), QImage::Format_ARGB32_Premultiplied);
    const QColor c = maskColor();
    for (int j = 0; j < field_.height(); ++j) {
        auto* row = reinterpret_cast<QRgb*>(mask_.scanLine(j));
        for (int i = 0; i < field_.width(); ++i) {
            const int a = static_cast<int>(std::lround(fr[static_cast<size_t>(j) * static_cast<size_t>(field_.width()) + static_cast<size_t>(i)] * 128));
            row[i] = qPremultiply(qRgba(c.red(), c.green(), c.blue(), a));
        }
    }
    return mask_;
}

void LiquifyDialog::composeBackdrop()
{
    const int key = backdropUse_->currentIndex();
    if (key == backdropKey_ && backdropDoc_) return;
    backdropKey_ = key;
    // Tous les calques : le document tel qu'il est ; un seul calque : lui seul, même masqué (PhotoCraft)
    backdropDoc_ = session_->doc();
    if (key > 0) backdropDoc_->isolateLayer(backdropLayers_[static_cast<size_t>(key - 1)]);
    backdrop_ = {};
}

const QImage& LiquifyDialog::backdrop()
{
    composeBackdrop();
    if (backdrop_.isNull()) {
        QImage full(bounds_.w, bounds_.h, QImage::Format_RGBA8888_Premultiplied);
        backdropDoc_->composite(bounds_, full.bits(), full.bytesPerLine());
        backdrop_ = full.scaled(pw_, ph_, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    return backdrop_;
}

void LiquifyDialog::maskFrom(int mode, int source)
{
    const img::Document& doc = session_->doc();
    const img::Plane* target = &input_;
    const img::Layer* layer = doc.activeLayer();
    std::function<float(double, double)> fn;
    if (source == 0) {
        const img::Mask& sel = doc.selection();
        fn = [&sel](double x, double y) { return sel.at(static_cast<int>(x), static_cast<int>(y)) / 255.0f; };
    } else if (source == 1) {
        fn = [target](double x, double y) { return target->pixelAt(static_cast<int>(x), static_cast<int>(y)).a / 255.0f; };
    } else {
        if (!layer || !layer->mask) return;
        const auto m = std::make_shared<const img::LayerMask>(img::mergedMask(*layer->mask, doc.bounds())); // le résultat des masques composés
        fn = [m](double x, double y) { return m->value(static_cast<int>(x), static_cast<int>(y)) / 255.0f; };
    }
    pushUndo();
    field_.combineFreeze(fn, mode);
    maskDirty_ = true;
    view_->update();
}

void LiquifyDialog::saveMesh()
{
    const QString file = QFileDialog::getSaveFileName(this, tr("Enregistrer le maillage"), tr("Maillage.msh"), tr("Maillage (*.msh)"));
    if (file.isEmpty()) return;
    QFile out(file);
    if (!out.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, tr("Fluidité"), tr("Impossible d'enregistrer le maillage."));
        return;
    }
    QDataStream s(&out);
    s.setByteOrder(QDataStream::LittleEndian);
    s.setFloatingPointPrecision(QDataStream::SinglePrecision);
    s << kMeshMagic << quint32(1) << qint32(bounds_.w) << qint32(bounds_.h) << field_.cell() << qint32(field_.width()) << qint32(field_.height());
    for (const auto& v : field_.displacement()) s << v[0] << v[1];
    for (float f : field_.freeze()) s << f;
}

void LiquifyDialog::loadMesh(const QString& file)
{
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly)) return;
    QDataStream s(&in);
    s.setByteOrder(QDataStream::LittleEndian);
    s.setFloatingPointPrecision(QDataStream::SinglePrecision);
    quint32 magic = 0, version = 0;
    qint32 w = 0, h = 0, fw = 0, fh = 0;
    float cell = 0;
    s >> magic >> version >> w >> h >> cell >> fw >> fh;
    if (magic != kMeshMagic || version != 1 || w <= 0 || h <= 0 || fw <= 0 || fh <= 0 || static_cast<qint64>(fw) * fh > (qint64(1) << 24)) {
        QMessageBox::warning(this, tr("Fluidité"), tr("Ce fichier n'est pas un maillage valide."));
        return;
    }
    img::LiquifyField loaded(img::Rect{0, 0, w, h}, cell);
    if (loaded.width() != fw || loaded.height() != fh) {
        QMessageBox::warning(this, tr("Fluidité"), tr("Ce fichier n'est pas un maillage valide."));
        return;
    }
    std::vector<std::array<float, 2>> nodes(static_cast<size_t>(fw) * static_cast<size_t>(fh));
    std::vector<float> frozen(nodes.size());
    for (auto& v : nodes) s >> v[0] >> v[1];
    for (float& f : frozen) s >> f;
    if (s.status() != QDataStream::Ok) {
        QMessageBox::warning(this, tr("Fluidité"), tr("Ce fichier n'est pas un maillage valide."));
        return;
    }
    loaded.setNodes(std::move(nodes), std::move(frozen));
    pushUndo();
    stretchMesh(loaded);
}

// Un maillage d'une autre taille est étiré sur l'image (décalages mis à l'échelle)
void LiquifyDialog::stretchMesh(const img::LiquifyField& loaded)
{
    const double sx = static_cast<double>(bounds_.w) / loaded.bounds().w, sy = static_cast<double>(bounds_.h) / loaded.bounds().h, cell = loaded.cell();
    const int fw = loaded.width(), fh = loaded.height();
    const auto& d = loaded.displacement();
    const auto& fr = loaded.freeze();
    img::LiquifyField next(bounds_, field_.cell());
    const auto sample = [&](const auto& grid, double gx, double gy, auto zero) {
        gx = std::clamp(gx, 0.0, fw - 1.0);
        gy = std::clamp(gy, 0.0, fh - 1.0);
        const int i = std::min(static_cast<int>(gx), std::max(fw - 2, 0)), j = std::min(static_cast<int>(gy), std::max(fh - 2, 0));
        const double ax = gx - i, ay = gy - j;
        const int i1 = std::min(i + 1, fw - 1), j1 = std::min(j + 1, fh - 1);
        const auto at = [&](int x, int y) { return grid[static_cast<size_t>(y) * static_cast<size_t>(fw) + static_cast<size_t>(x)]; };
        auto r = zero;
        const auto mix = [&](auto a, auto b, double t) {
            if constexpr (std::is_same_v<decltype(a), float>) return static_cast<float>(a + (b - a) * t);
            else return std::array<float, 2>{static_cast<float>(a[0] + (b[0] - a[0]) * t), static_cast<float>(a[1] + (b[1] - a[1]) * t)};
        };
        r = mix(mix(at(i, j), at(i1, j), ax), mix(at(i, j1), at(i1, j1), ax), ay);
        return r;
    };
    std::vector<std::array<float, 2>> nd(next.displacement().size());
    std::vector<float> nf(nd.size());
    for (int j = 0; j < next.height(); ++j)
        for (int i = 0; i < next.width(); ++i) {
            const double x = (i * next.cell()) / sx, y = (j * next.cell()) / sy; // position dans le maillage chargé
            const auto v = sample(d, x / cell, y / cell, std::array<float, 2>{0, 0});
            const size_t n = static_cast<size_t>(j) * static_cast<size_t>(next.width()) + static_cast<size_t>(i);
            nd[n] = {static_cast<float>(v[0] * sx), static_cast<float>(v[1] * sy)};
            nf[n] = sample(fr, x / cell, y / cell, 0.0f);
        }
    next.setNodes(std::move(nd), std::move(nf));
    field_ = std::move(next);
    fieldReplaced();
}

bool LiquifyDialog::restoreState(const std::vector<std::string>& values)
{
    const auto saved = recordedMesh(values);
    if (!saved) return false;
    if (saved->pinEdges != pin_->isChecked() && pin_->isEnabled()) pin_->setChecked(saved->pinEdges);
    if (edited_) return true;
    if (saved->field.bounds() == bounds_ && saved->field.cell() == field_.cell()) setMesh(saved->field);
    else stretchMesh(saved->field);
    return true;
}

void LiquifyDialog::keyPressEvent(QKeyEvent* e)
{
    if (e->matches(QKeySequence::Undo)) {
        undo();
        return;
    }
    if (e->matches(QKeySequence::Redo)) {
        redo();
        return;
    }
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
        view_->setSpace(true);
        return;
    }
    if (e->modifiers() == Qt::NoModifier && e->key() == Qt::Key_P) {
        preview_->toggle();
        return;
    }
    if (e->modifiers() == Qt::NoModifier || e->modifiers() == Qt::ShiftModifier) {
        static const std::pair<int, LiquifyUiTool> keys[] = {
            {Qt::Key_W, LiquifyUiTool::ForwardWarp}, {Qt::Key_R, LiquifyUiTool::Reconstruct}, {Qt::Key_E, LiquifyUiTool::Smooth},
            {Qt::Key_C, LiquifyUiTool::Twirl},       {Qt::Key_S, LiquifyUiTool::Pucker},      {Qt::Key_B, LiquifyUiTool::Bloat},
            {Qt::Key_O, LiquifyUiTool::PushLeft},    {Qt::Key_F, LiquifyUiTool::Freeze},      {Qt::Key_D, LiquifyUiTool::Thaw},
            {Qt::Key_L, LiquifyUiTool::Lasso},       {Qt::Key_H, LiquifyUiTool::Hand},        {Qt::Key_Z, LiquifyUiTool::Zoom},
        };
        for (const auto& [k, t] : keys)
            if (e->key() == k) {
                setTool(t);
                return;
            }
        // [ et ] : taille de la forme
        if (e->key() == Qt::Key_BracketLeft || e->key() == Qt::Key_BracketRight) {
            const double v = size_->value();
            size_->setValue(e->key() == Qt::Key_BracketLeft ? std::min(std::round(v * 0.9), v - 1) : std::max(std::round(v * 1.1), v + 1));
            view_->update();
            return;
        }
    }
    if (e->modifiers() == Qt::ControlModifier) {
        switch (e->key()) {
        case Qt::Key_H: showMask_->toggle(); return;
        case Qt::Key_I: maskOp(&img::LiquifyField::invertFreeze); return;
        case Qt::Key_D: maskOp(&img::LiquifyField::thawAll); return;
        case Qt::Key_1: view_->zoomTo(1); return;
        default: break;
        }
    }
    if (e->modifiers() & Qt::ControlModifier) {
        if (e->key() == Qt::Key_0) {
            view_->fit();
            return;
        }
        if (e->key() == Qt::Key_Plus || e->key() == Qt::Key_Equal) {
            view_->zoomStep(true);
            return;
        }
        if (e->key() == Qt::Key_Minus) {
            view_->zoomStep(false);
            return;
        }
    }
    QDialog::keyPressEvent(e);
}

std::optional<LastFilter> runLiquify(QWidget* parent, Session* session)
{
    if (!session->canAdjust()) return std::nullopt;
    LiquifyDialog dlg(parent, session);
    // La boîte relâche la barre d'espace (main) même hors de la vue
    struct SpaceUp : QObject {
        LiquifyDialog* d;
        bool eventFilter(QObject*, QEvent* e) override
        {
            if (e->type() == QEvent::KeyRelease) {
                auto* k = static_cast<QKeyEvent*>(e);
                if (k->key() == Qt::Key_Space && !k->isAutoRepeat()) d->view()->setSpace(false);
            }
            return false;
        }
    } up;
    up.d = &dlg;
    dlg.installEventFilter(&up);
    dlg.view()->installEventFilter(&up);
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    const auto mesh = std::make_shared<const img::LiquifyMesh>(img::LiquifyMesh{dlg.field(), dlg.pinEdges()});
    lastMesh() = mesh->field;
    // Tout restauré : rien à ajouter, mais un filtre dynamique qu'on modifie perd sa déformation (PhotoCraft)
    if (mesh->field.identity() && !session->editedFilterValues()) return std::nullopt;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = session->applyFilterNow(liquifyFilter(mesh), QObject::tr("Fluidité"));
    QApplication::restoreOverrideCursor();
    if (!ok) return std::nullopt;
    // Dernier filtre : le même maillage
    return LastFilter{QObject::tr("Fluidité"), {[mesh](img::FloatImage& px, int w, int h, int x0, int y0) { img::liquifyStraight(px, w, h, x0, y0, mesh->field, mesh->pinEdges); },
                                                img::FilterReach::Canvas, {img::FilterSamples::Channels, {}, {}}}};
}

Session::Filter recordedLiquify(const std::vector<std::string>& values)
{
    auto mesh = recordedMesh(values);
    if (!mesh) return {};
    return liquifyFilter(std::make_shared<const img::LiquifyMesh>(std::move(*mesh)));
}
