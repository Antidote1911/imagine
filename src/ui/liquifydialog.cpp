#include "liquifydialog.h"

#include "icons.h"
#include "session.h"

#include "core/document.h"
#include "core/layer.h"
#include "core/liquify.h"
#include "core/mask.h"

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

} // namespace

// Outils de la colonne de gauche, dans l'ordre de Photoshop
enum class LiquifyUiTool { ForwardWarp, Reconstruct, Smooth, Twirl, Pucker, Bloat, PushLeft, Freeze, Thaw, Face, Hand, Zoom };

class LiquifyView;

class LiquifyDialog : public QDialog {
public:
    // Contexte de traduction propre à la boîte (pas de Q_OBJECT : classe interne au fichier)
    static QString tr(const char* text) { return QCoreApplication::translate("LiquifyDialog", text); }
    LiquifyDialog(QWidget* parent, Session* session);
    ~LiquifyDialog() override { gCurrent = nullptr; }

    // Pour les tests
    img::LiquifyField& field() { return field_; }
    LiquifyView* view() const { return view_; }
    void setTool(LiquifyUiTool t);
    bool pinEdges() const { return pin_->isChecked(); }

    // Coup de forme (points du document) : début, suite, fin
    void strokeStart(QPointF doc, double pressure, bool alt);
    void strokeTo(QPointF doc, double pressure);
    void strokeEnd();
    void strokeHold(); // la forme tenue immobile : les outils qui agissent sur place continuent
    bool stroking() const { return stroking_; }
    LiquifyUiTool tool() const { return tool_; }
    double brushSize() const { return size_->value(); }
    void setBrushSize(double v) { size_->setValue(v); }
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
    int backdropMode() const { return backdropMode_->currentIndex(); } // 0 Devant, 1 Derrière, 2 Fusionné
    double backdropOpacity() const { return backdropOpacity_->value() / 100.0; }

private:
    img::LiquifyBrush brush(bool alt) const;
    void pushUndo();
    void refresh(img::Rect docDirty); // aperçu recalculé dans la zone ; vide : tout
    void fieldReplaced();
    void maskFrom(int mode, int source);
    void reconstructDialog();
    void saveMesh();
    void loadMesh(const QString& file);
    void setMesh(const img::LiquifyField& f);
    void keyPressEvent(QKeyEvent* e) override;

    Session* session_;
    img::Rect bounds_;
    img::LiquifyField field_;
    std::vector<uint8_t> source_; // le calque réduit (RGBA prémultiplié)
    std::vector<uint8_t> shown_;  // à travers le champ
    int pw_ = 0, ph_ = 0;
    double proxyScale_ = 1;
    QImage image_;
    QImage mask_;
    bool maskDirty_ = true;
    QImage backdrop_;
    int backdropKey_ = -2;

    LiquifyUiTool tool_ = LiquifyUiTool::ForwardWarp;
    bool stroking_ = false, strokeAlt_ = false;
    QPointF last_;
    double lastPressure_ = 1;
    std::deque<img::LiquifyField> undo_, redo_;

    LiquifyView* view_ = nullptr;
    QButtonGroup* tools_ = nullptr;
    QDoubleSpinBox *size_ = nullptr, *density_ = nullptr, *pressure_ = nullptr, *rate_ = nullptr;
    QCheckBox *stylus_ = nullptr, *pin_ = nullptr;
    QCheckBox *showImage_ = nullptr, *showMesh_ = nullptr, *showMask_ = nullptr, *showBackdrop_ = nullptr, *preview_ = nullptr;
    QComboBox *meshSize_ = nullptr, *meshColor_ = nullptr, *maskColor_ = nullptr, *backdropUse_ = nullptr, *backdropMode_ = nullptr;
    QSpinBox* backdropOpacity_ = nullptr;
    QPushButton* loadLast_ = nullptr;
    std::vector<int> backdropLayers_; // index des calques de la liste Utiliser (après « Tous les calques »)
};

class LiquifyView : public QWidget {
public:
    explicit LiquifyView(LiquifyDialog* dlg) : dlg_(dlg)
    {
        setObjectName(QStringLiteral("liquifyView"));
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setMinimumSize(480, 360);
        setAttribute(Qt::WA_OpaquePaintEvent);
        hold_.setInterval(33); // la forme tenue immobile agit 30 fois par seconde
        connect(&hold_, &QTimer::timeout, this, [this] { dlg_->strokeHold(); });
    }

    // Repère : point du document → point de la vue
    QPointF toView(QPointF doc) const { return origin_ + doc * scale_; }
    QPointF toDoc(QPointF v) const { return (v - origin_) / scale_; }
    double scale() const { return scale_; }
    void fit()
    {
        const QSizeF doc(dlg_->image().width() / dlg_->proxyScale(), dlg_->image().height() / dlg_->proxyScale());
        if (doc.isEmpty() || width() < 10) return;
        scale_ = std::min({(width() - 20) / doc.width(), (height() - 20) / doc.height(), 1.0});
        origin_ = QPointF((width() - doc.width() * scale_) / 2, (height() - doc.height() * scale_) / 2);
        fitted_ = true;
        update();
    }
    void zoomAt(QPointF at, double factor)
    {
        const QPointF doc = toDoc(at);
        scale_ = std::clamp(scale_ * factor, 0.01, 32.0);
        origin_ = at - doc * scale_;
        fitted_ = false;
        update();
    }
    void setSpace(bool down)
    {
        space_ = down;
        updateCursor();
    }
    void updateCursor()
    {
        const LiquifyUiTool t = dlg_->tool();
        if (space_ || t == LiquifyUiTool::Hand) setCursor(panning_ ? Qt::ClosedHandCursor : Qt::OpenHandCursor);
        else if (t == LiquifyUiTool::Zoom) setCursor(Qt::CrossCursor);
        else setCursor(Qt::BlankCursor);
        update();
    }

protected:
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
        const QImage& img = dlg_->image();
        const QRectF target(origin_, QSizeF(img.width() / dlg_->proxyScale(), img.height() / dlg_->proxyScale()) * scale_);
        // Damier sous l'image
        {
            p.save();
            p.setClipRect(target);
            const int c = 8;
            p.fillRect(target, Qt::white);
            for (int y = static_cast<int>(target.top()); y < target.bottom(); y += c)
                for (int x = static_cast<int>(target.left()) + (((y - static_cast<int>(target.top())) / c) % 2) * c; x < target.right(); x += 2 * c)
                    p.fillRect(x, y, c, c, QColor(204, 204, 204));
            p.restore();
        }
        p.setRenderHint(QPainter::SmoothPixmapTransform, scale_ < 2);
        const bool back = dlg_->showBackdrop() && !dlg_->backdrop().isNull();
        if (back && dlg_->backdropMode() != 0) {
            p.setOpacity(dlg_->backdropMode() == 2 ? 1.0 : dlg_->backdropOpacity());
            p.drawImage(target, dlg_->backdrop());
            p.setOpacity(1);
        }
        if (dlg_->showImage()) {
            p.setOpacity(back && dlg_->backdropMode() == 2 ? 1.0 - dlg_->backdropOpacity() : 1.0);
            p.drawImage(target, img);
            p.setOpacity(1);
        }
        if (back && dlg_->backdropMode() == 0) {
            p.setOpacity(dlg_->backdropOpacity());
            p.drawImage(target, dlg_->backdrop());
            p.setOpacity(1);
        }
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
        // Contour de la forme
        const LiquifyUiTool t = dlg_->tool();
        if (underMouse() && !space_ && t != LiquifyUiTool::Hand && t != LiquifyUiTool::Zoom && t != LiquifyUiTool::Face) {
            const double r = dlg_->brushSize() / 2 * scale_;
            p.setRenderHint(QPainter::Antialiasing);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(0, 0, 0, 160), 3));
            p.drawEllipse(mouse_, r, r);
            p.setPen(QPen(Qt::white, 1));
            p.drawEllipse(mouse_, r, r);
        }
    }
    void paintMesh(QPainter& p, const QRectF& target)
    {
        const img::LiquifyField& f = dlg_->field();
        const img::Rect b = f.bounds();
        const double step = dlg_->meshStep();
        p.save();
        p.setClipRect(target);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(dlg_->meshColor(), 1));
        // Le maillage suit le contenu : un point p de l'image est montré en p − d(p) (premier ordre)
        const auto moved = [&](double x, double y) {
            const auto d = f.sample(x, y);
            return toView(QPointF(x - d[0], y - d[1]));
        };
        const double sub = std::max(step / 8, 2.0);
        for (double y = b.y; y <= b.bottom(); y += step) {
            QPainterPath path(moved(b.x, y));
            for (double x = b.x + sub; x <= b.right() + sub / 2; x += sub) path.lineTo(moved(std::min<double>(x, b.right()), y));
            p.drawPath(path);
        }
        for (double x = b.x; x <= b.right(); x += step) {
            QPainterPath path(moved(x, b.y));
            for (double y = b.y + sub; y <= b.bottom() + sub / 2; y += sub) path.lineTo(moved(x, std::min<double>(y, b.bottom())));
            p.drawPath(path);
        }
        p.restore();
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        mouse_ = e->position();
        if (e->button() != Qt::LeftButton) return;
        const LiquifyUiTool t = dlg_->tool();
        if (space_ || t == LiquifyUiTool::Hand) {
            panning_ = true;
            panFrom_ = e->position();
            updateCursor();
            return;
        }
        if (t == LiquifyUiTool::Zoom) {
            zoomAt(e->position(), (e->modifiers() & Qt::AltModifier) ? 0.5 : 2.0);
            return;
        }
        if (t == LiquifyUiTool::Face) return;
        const double pressure = dlg_->useStylus() ? pressureOf(e) : 1.0;
        if ((e->modifiers() & Qt::ShiftModifier) && hasLast_) {
            // Maj : ligne droite depuis le dernier point
            dlg_->strokeStart(lastDoc_, pressure, e->modifiers() & Qt::AltModifier);
            dlg_->strokeTo(toDoc(e->position()), pressure);
        } else {
            dlg_->strokeStart(toDoc(e->position()), pressure, e->modifiers() & Qt::AltModifier);
        }
        hold_.start();
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        const QPointF before = mouse_;
        mouse_ = e->position();
        if (panning_) {
            origin_ += e->position() - panFrom_;
            panFrom_ = e->position();
            fitted_ = false;
            update();
            return;
        }
        if (dlg_->stroking()) dlg_->strokeTo(toDoc(e->position()), dlg_->useStylus() ? pressureOf(e) : 1.0);
        const double r = dlg_->brushSize() / 2 * scale_ + 4;
        update(QRectF(before - QPointF(r, r), QSizeF(2 * r, 2 * r)).toAlignedRect().united(QRectF(mouse_ - QPointF(r, r), QSizeF(2 * r, 2 * r)).toAlignedRect()));
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return;
        if (panning_) {
            panning_ = false;
            updateCursor();
            return;
        }
        hold_.stop();
        if (dlg_->stroking()) {
            lastDoc_ = toDoc(e->position());
            hasLast_ = true;
            dlg_->strokeEnd();
        }
    }
    void wheelEvent(QWheelEvent* e) override
    {
        if (e->modifiers() & (Qt::ControlModifier | Qt::AltModifier)) {
            zoomAt(e->position(), e->angleDelta().y() > 0 ? 1.25 : 0.8);
        } else {
            origin_ += QPointF(e->angleDelta().x(), e->angleDelta().y()) / 2;
            fitted_ = false;
            update();
        }
    }
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }

private:
    static double pressureOf(const QMouseEvent* e)
    {
        const auto& pts = e->points();
        if (pts.isEmpty() || e->pointerType() != QPointingDevice::PointerType::Pen) return 1.0;
        return std::clamp(pts.first().pressure(), 0.0, 1.0);
    }

    LiquifyDialog* dlg_;
    double scale_ = 1;
    QPointF origin_;
    bool fitted_ = true, first_ = true, space_ = false, panning_ = false, hasLast_ = false;
    QPointF panFrom_, mouse_, lastDoc_;
    QTimer hold_;
};

LiquifyDialog* currentLiquifyDialog() { return gCurrent; }

LiquifyDialog::LiquifyDialog(QWidget* parent, Session* session) : QDialog(parent), session_(session)
{
    gCurrent = this;
    setWindowTitle(tr("Fluidité"));
    setObjectName(QStringLiteral("liquifyDialog"));
    bounds_ = session->doc().bounds();
    field_ = img::LiquifyField(bounds_, img::LiquifyField::autoCell(bounds_));

    // Le calque cible, réduit à 4 Mpx au plus pour l'aperçu
    {
        const img::Plane* target = session->paintTarget();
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
        }
        shown_ = source_;
        image_ = QImage(shown_.data(), pw_, ph_, pw_ * 4, QImage::Format_RGBA8888_Premultiplied);
    }

    // Une sélection protège ce qui est hors d'elle (masque de blocage de départ)
    const img::Mask& sel = session->doc().selection();
    if (!sel.empty()) field_.combineFreeze([&sel](double x, double y) { return 1.0f - sel.at(static_cast<int>(x), static_cast<int>(y)) / 255.0f; }, 0);

    QSettings st;
    st.beginGroup(QStringLiteral("liquify"));

    // Colonne des outils, dans l'ordre de Photoshop
    auto* strip = new QVBoxLayout;
    strip->setSpacing(2);
    tools_ = new QButtonGroup(this);
    struct ToolDef {
        LiquifyUiTool tool;
        const char* name;
        const char* icon;
        const char* key;
        const char* object;
    };
    const ToolDef defs[] = {
        {LiquifyUiTool::ForwardWarp, QT_TR_NOOP("Outil Déformation avant"), "pointer", "W", "liquifyForwardWarp"},
        {LiquifyUiTool::Reconstruct, QT_TR_NOOP("Outil Reconstruction"), "undo-2", "R", "liquifyReconstructTool"},
        {LiquifyUiTool::Smooth, QT_TR_NOOP("Outil Lissage"), "spline", "E", "liquifySmooth"},
        {LiquifyUiTool::Twirl, QT_TR_NOOP("Outil Tourbillon horaire"), "rotate-cw", "C", "liquifyTwirl"},
        {LiquifyUiTool::Pucker, QT_TR_NOOP("Outil Contraction"), "circle-dot", "S", "liquifyPucker"},
        {LiquifyUiTool::Bloat, QT_TR_NOOP("Outil Dilatation"), "circle", "B", "liquifyBloat"},
        {LiquifyUiTool::PushLeft, QT_TR_NOOP("Outil Décalage à gauche"), "arrow-left-right", "O", "liquifyPushLeft"},
        {LiquifyUiTool::Freeze, QT_TR_NOOP("Outil Masque de blocage"), "lock", "F", "liquifyFreeze"},
        {LiquifyUiTool::Thaw, QT_TR_NOOP("Outil Masque de libération"), "eraser", "D", "liquifyThaw"},
        {LiquifyUiTool::Face, QT_TR_NOOP("Outil Visage"), "user", "A", "liquifyFace"},
        {LiquifyUiTool::Hand, QT_TR_NOOP("Outil Main"), "hand", "H", "liquifyHand"},
        {LiquifyUiTool::Zoom, QT_TR_NOOP("Outil Zoom"), "zoom-in", "Z", "liquifyZoom"},
    };
    for (const ToolDef& d : defs) {
        auto* b = new QToolButton;
        b->setObjectName(QString::fromLatin1(d.object));
        b->setIcon(icons::get(QString::fromLatin1(d.icon)));
        b->setIconSize(QSize(18, 18));
        b->setCheckable(true);
        b->setAutoRaise(true);
        b->setToolTip(QStringLiteral("%1 (%2)").arg(tr(d.name), QString::fromLatin1(d.key)));
        // Fluidité de visage : il faut reconnaître les visages ; pas encore fait
        if (d.tool == LiquifyUiTool::Face) b->setEnabled(false);
        tools_->addButton(b, static_cast<int>(d.tool));
        strip->addWidget(b);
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
    {
        auto* g = new QGroupBox(tr("Options de la forme"));
        auto* f = new QFormLayout(g);
        size_ = spin("liquifySize", 1, 15000, st.value(QStringLiteral("size"), 100).toDouble());
        density_ = spin("liquifyDensity", 0, 100, st.value(QStringLiteral("density"), 50).toDouble());
        pressure_ = spin("liquifyPressure", 1, 100, st.value(QStringLiteral("pressure"), 100).toDouble());
        rate_ = spin("liquifyRate", 0, 100, st.value(QStringLiteral("rate"), 80).toDouble());
        f->addRow(tr("Taille :"), size_);
        f->addRow(tr("Densité :"), density_);
        f->addRow(tr("Pression :"), pressure_);
        f->addRow(tr("Vitesse :"), rate_);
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
        const auto op = [this](void (img::LiquifyField::*fn)()) {
            pushUndo();
            (field_.*fn)();
            maskDirty_ = true;
            refresh({});
        };
        connect(none, &QPushButton::clicked, this, [op] { op(&img::LiquifyField::thawAll); });
        connect(all, &QPushButton::clicked, this, [op] { op(&img::LiquifyField::freezeAll); });
        connect(inv, &QPushButton::clicked, this, [op] { op(&img::LiquifyField::invertFreeze); });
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
        showMask_->setChecked(true);
        showBackdrop_ = new QCheckBox(tr("Afficher l'arrière-plan"));
        showBackdrop_->setObjectName(QStringLiteral("liquifyShowBackdrop"));
        backdropUse_ = new QComboBox;
        backdropUse_->setObjectName(QStringLiteral("liquifyBackdropUse"));
        backdropUse_->addItem(tr("Tous les calques"));
        const img::Document& doc = session->doc();
        for (int i = doc.layerCount() - 1; i >= 0; --i) {
            if (i == doc.active() || doc.layer(i).group) continue;
            backdropUse_->addItem(QString::fromStdString(doc.layer(i).name));
            backdropLayers_.push_back(i);
        }
        backdropMode_ = new QComboBox;
        backdropMode_->setObjectName(QStringLiteral("liquifyBackdropMode"));
        backdropMode_->addItems({tr("Devant"), tr("Derrière"), tr("Fusionné")});
        backdropOpacity_ = new QSpinBox;
        backdropOpacity_->setObjectName(QStringLiteral("liquifyBackdropOpacity"));
        backdropOpacity_->setRange(0, 100);
        backdropOpacity_->setValue(50);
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
        for (QCheckBox* c : {showImage_, showMesh_, showMask_, showBackdrop_}) connect(c, &QCheckBox::toggled, view_, qOverload<>(&QWidget::update));
        for (QComboBox* c : {meshSize_, meshColor_, backdropUse_, backdropMode_}) connect(c, &QComboBox::currentIndexChanged, view_, qOverload<>(&QWidget::update));
        connect(maskColor_, &QComboBox::currentIndexChanged, this, [this] {
            maskDirty_ = true;
            view_->update();
        });
        connect(backdropOpacity_, &QSpinBox::valueChanged, view_, qOverload<>(&QWidget::update));
        pv->addWidget(g);
    }
    {
        auto* g = new QGroupBox(tr("Options de reconstruction de la forme"));
        auto* row = new QHBoxLayout(g);
        auto* rec = new QPushButton(tr("Reconstruire..."));
        rec->setObjectName(QStringLiteral("liquifyReconstruct"));
        auto* restore = new QPushButton(tr("Restaurer tout"));
        restore->setObjectName(QStringLiteral("liquifyRestoreAll"));
        row->addWidget(rec);
        row->addWidget(restore);
        connect(rec, &QPushButton::clicked, this, [this] { reconstructDialog(); });
        connect(restore, &QPushButton::clicked, this, [this] {
            pushUndo();
            field_.restoreAll();
            refresh({});
        });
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
    preview_->setChecked(true);
    connect(preview_, &QCheckBox::toggled, this, [this] { refresh({}); });
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* bottom = new QHBoxLayout;
    bottom->addWidget(preview_);
    bottom->addStretch();
    bottom->addWidget(box);

    auto* right = new QVBoxLayout;
    right->addWidget(scroll, 1);
    right->addLayout(bottom);
    auto* main = new QHBoxLayout(this);
    main->addLayout(strip);
    main->addWidget(view_, 1);
    main->addLayout(right);
    resize(1200, 800);
    view_->updateCursor();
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
    });
}

double LiquifyDialog::meshStep() const
{
    static constexpr double steps[] = {64, 40, 24}; // Petit, Moyen, Grand (PhotoCraft : 64 et 24)
    return steps[std::clamp(meshSize_->currentIndex(), 0, 2)];
}

void LiquifyDialog::setTool(LiquifyUiTool t)
{
    if (t == LiquifyUiTool::Face) return;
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
    if (undo_.empty()) return;
    redo_.push_back(field_);
    setMesh(undo_.back());
    undo_.pop_back();
}

void LiquifyDialog::redo()
{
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

void LiquifyDialog::strokeEnd() { stroking_ = false; }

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
    if (view_) view_->update();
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

const QImage& LiquifyDialog::backdrop()
{
    const int key = backdropUse_->currentIndex();
    if (key == backdropKey_) return backdrop_;
    backdropKey_ = key;
    // Le document sans le calque modifié (Tous les calques) ou un seul calque, réduit comme l'aperçu
    img::Document copy = session_->doc();
    for (int i = 0; i < copy.layerCount(); ++i) {
        img::Layer& l = copy.layer(i);
        if (i == copy.active()) l.visible = false;
        else if (key > 0 && !l.group && i != backdropLayers_[static_cast<size_t>(key - 1)]) l.visible = false;
    }
    QImage full(bounds_.w, bounds_.h, QImage::Format_RGBA8888_Premultiplied);
    copy.composite(bounds_, full.bits(), full.bytesPerLine());
    backdrop_ = full.scaled(pw_, ph_, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    return backdrop_;
}

void LiquifyDialog::maskFrom(int mode, int source)
{
    pushUndo();
    const img::Document& doc = session_->doc();
    const img::Plane* target = session_->paintTarget();
    const img::Layer* layer = doc.activeLayer();
    std::function<float(double, double)> fn;
    if (source == 0) {
        const img::Mask& sel = doc.selection();
        fn = [&sel](double x, double y) { return sel.at(static_cast<int>(x), static_cast<int>(y)) / 255.0f; };
    } else if (source == 1) {
        fn = [target](double x, double y) { return target->pixelAt(static_cast<int>(x), static_cast<int>(y)).a / 255.0f; };
    } else {
        if (!layer || !layer->mask) return;
        const img::LayerMask* m = &*layer->mask;
        fn = [m](double x, double y) { return m->value(static_cast<int>(x), static_cast<int>(y)) / 255.0f; };
    }
    field_.combineFreeze(fn, mode);
    maskDirty_ = true;
    view_->update();
}

void LiquifyDialog::reconstructDialog()
{
    // « Rétablir la reconstruction » : Quantité, appliquée en direct
    QDialog d(this);
    d.setWindowTitle(tr("Rétablir la reconstruction"));
    auto* f = new QFormLayout(&d);
    auto* amount = new QSpinBox;
    amount->setObjectName(QStringLiteral("liquifyReconstructAmount"));
    amount->setRange(0, 100);
    amount->setValue(100);
    auto* slider = new QSlider(Qt::Horizontal);
    slider->setRange(0, 100);
    slider->setValue(100);
    connect(slider, &QSlider::valueChanged, amount, &QSpinBox::setValue);
    connect(amount, &QSpinBox::valueChanged, slider, &QSlider::setValue);
    f->addRow(tr("Quantité :"), amount);
    f->addRow(slider);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(box, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    f->addRow(box);
    const img::LiquifyField before = field_;
    connect(amount, &QSpinBox::valueChanged, this, [&](int v) {
        field_ = before;
        field_.reconstructAll(v);
        refresh({});
    });
    field_.reconstructAll(100);
    refresh({});
    if (d.exec() == QDialog::Accepted) {
        undo_.push_back(before);
        redo_.clear();
    } else {
        setMesh(before);
    }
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
    std::vector<std::array<float, 2>> d(static_cast<size_t>(fw) * static_cast<size_t>(fh));
    std::vector<float> fr(d.size());
    for (auto& v : d) s >> v[0] >> v[1];
    for (float& f : fr) s >> f;
    if (s.status() != QDataStream::Ok) {
        QMessageBox::warning(this, tr("Fluidité"), tr("Ce fichier n'est pas un maillage valide."));
        return;
    }
    // Un maillage d'une autre taille est étiré sur l'image (décalages mis à l'échelle)
    const double sx = static_cast<double>(bounds_.w) / w, sy = static_cast<double>(bounds_.h) / h;
    pushUndo();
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
    if (e->modifiers() == Qt::NoModifier || e->modifiers() == Qt::ShiftModifier) {
        static const std::pair<int, LiquifyUiTool> keys[] = {
            {Qt::Key_W, LiquifyUiTool::ForwardWarp}, {Qt::Key_R, LiquifyUiTool::Reconstruct}, {Qt::Key_E, LiquifyUiTool::Smooth},
            {Qt::Key_C, LiquifyUiTool::Twirl},       {Qt::Key_S, LiquifyUiTool::Pucker},      {Qt::Key_B, LiquifyUiTool::Bloat},
            {Qt::Key_O, LiquifyUiTool::PushLeft},    {Qt::Key_F, LiquifyUiTool::Freeze},      {Qt::Key_D, LiquifyUiTool::Thaw},
            {Qt::Key_H, LiquifyUiTool::Hand},        {Qt::Key_Z, LiquifyUiTool::Zoom},
        };
        for (const auto& [k, t] : keys)
            if (e->key() == k) {
                setTool(t);
                return;
            }
        // [ et ] : taille de la forme
        if (e->key() == Qt::Key_BracketLeft || e->key() == Qt::Key_BracketRight) {
            const double v = size_->value();
            const double step = v < 10 ? 1 : v < 100 ? 5 : v < 500 ? 25 : 100;
            size_->setValue(e->key() == Qt::Key_BracketLeft ? v - step : v + step);
            view_->update();
            return;
        }
    }
    if (e->modifiers() & Qt::ControlModifier) {
        if (e->key() == Qt::Key_0) {
            view_->fit();
            return;
        }
        if (e->key() == Qt::Key_Plus || e->key() == Qt::Key_Equal) {
            view_->zoomAt(QPointF(view_->width() / 2.0, view_->height() / 2.0), 2);
            return;
        }
        if (e->key() == Qt::Key_Minus) {
            view_->zoomAt(QPointF(view_->width() / 2.0, view_->height() / 2.0), 0.5);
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
    const img::LiquifyField field = dlg.field();
    const bool pin = dlg.pinEdges();
    lastMesh() = field;
    if (field.identity()) return std::nullopt;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = session->applyFilterNow([field, pin](img::Plane& p, const img::Rect&, const img::Mask& sel) { return img::liquifyLayer(p, sel, field, pin); },
                                            QObject::tr("Fluidité"));
    QApplication::restoreOverrideCursor();
    if (!ok) return std::nullopt;
    // Dernier filtre : le même maillage
    return LastFilter{QObject::tr("Fluidité"), [field, pin](img::FloatImage& px, int w, int h, int x0, int y0) {
                          img::Plane plane;
                          plane.x = x0;
                          plane.y = y0;
                          std::vector<uint8_t> raw(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
                          for (size_t i = 0; i < raw.size() / 4; ++i) {
                              const float a = std::clamp(px[i * 4 + 3], 0.0f, 1.0f);
                              for (int c = 0; c < 3; ++c) raw[i * 4 + static_cast<size_t>(c)] = static_cast<uint8_t>(std::lround(std::clamp(px[i * 4 + static_cast<size_t>(c)], 0.0f, 1.0f) * a * 255));
                              raw[i * 4 + 3] = static_cast<uint8_t>(std::lround(a * 255));
                          }
                          plane.pixels.writeRect({0, 0, w, h}, raw.data(), static_cast<std::ptrdiff_t>(w) * 4);
                          img::applyLiquify(plane, field, pin);
                          plane.pixels.readRect({0, 0, w, h}, raw.data(), static_cast<std::ptrdiff_t>(w) * 4);
                          for (size_t i = 0; i < raw.size() / 4; ++i) {
                              const float a = raw[i * 4 + 3] / 255.0f;
                              for (int c = 0; c < 3; ++c) px[i * 4 + static_cast<size_t>(c)] = a > 0 ? std::min(1.0f, raw[i * 4 + static_cast<size_t>(c)] / 255.0f / a) : 0.0f;
                              px[i * 4 + 3] = a;
                          }
                      }};
}
