#include "lensdialog.h"
#include "lensprofile.h"
#include "lenssearch.h"
#include "screenzoom.h"
#include "angledial.h"
#include <QFileDialog>
#include <QFileInfo>
#include <QSaveFile>
#include <QMenu>
#include "core/smartobject.h"
#include "core/rawfile.h"
#include <QMessageBox>

#include "colorpicker.h"

#include "icons.h"
#include "startfolder.h"

#include <QApplication>
#include <QCoreApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {

enum class LensTool { RemoveDistortion, Straighten, MoveGrid, Hand, Zoom };

class LensDialog;
LensDialog* gCurrent = nullptr;

// Focales des profils génériques proposés (équivalent 24 × 36)
constexpr int kFocals[] = {12, 16, 20, 24, 28, 35, 50, 85, 135, 200};

// Dernière correction appliquée (Paramètres › Correction précédente)
std::optional<LensPreset>& previousCorrection()
{
    static std::optional<LensPreset> last;
    return last;
}

class LensView;

class LensDialog : public QDialog {
public:
    // Contexte de traduction propre à la boîte (pas de Q_OBJECT : classe interne au fichier)
    static QString tr(const char* text) { return QCoreApplication::translate("LensDialog", text); }
    LensDialog(QWidget* parent, Session* session, const img::Plane& target);
    ~LensDialog() override { gCurrent = nullptr; }

    img::LensCorrection settings() const; // ce que la boîte applique (échelle automatique comprise)
    LensPreset preset() const;
    std::string capture() const;
    bool restore(const std::vector<std::string>& values);
    LensTool tool() const { return tool_; }
    void setTool(LensTool t);
    const QImage& image() const { return image_; }
    QSize docSize() const { return {bounds_.w, bounds_.h}; }
    double proxyScale() const { return proxyScale_; }
    bool showGrid() const { return grid_->isChecked(); }
    int gridSize() const { return gridSize_->value(); }
    QColor gridColor() const { return gridColor_; }
    QPointF& gridOffset() { return gridOffset_; }

    // Gestes des outils (points du document)
    void distortionDrag(QPointF from, QPointF to, double startValue);
    double distortion() const { return distortion_->value(); }
    void straighten(QPointF a, QPointF b);

private:
    QDoubleSpinBox* slider(QGridLayout* grid, int row, const QString& label, double min, double max, double value, const QString& name,
                           const QString& left = {}, const QString& right = {});
    void refresh();
    void setValues(const img::LensCorrection& lc);
    void markCustom();
    void filterProfiles(int from = 0);
    void selectProfile(int row);

    img::Rect bounds_;
    std::vector<uint8_t> source_, shown_;
    int pw_ = 1, ph_ = 1;
    double proxyScale_ = 1;
    QImage image_;
    LensTool tool_ = LensTool::RemoveDistortion;
    LensView* view_ = nullptr;
    QButtonGroup* tools_ = nullptr;
    QCheckBox *autoDistortion_, *autoCa_, *autoVignette_, *autoScale_, *preview_, *grid_;
    QComboBox *edge_, *settings_;
    std::array<QComboBox*, 3> criteria_{};
    img::CameraInfo camera_;
    std::function<void(const LensPreset&)> applyPreset_;
    QListWidget* profiles_;
    struct ProfileEntry {
        img::LensProfile profile;
        img::CameraInfo calibration; // EXIF utilisés pour interpoler ce profil précis
    };
    std::vector<ProfileEntry> available_;
    QDoubleSpinBox *distortion_, *redCyan_, *greenMagenta_, *blueYellow_, *vigAmount_, *vigMid_, *vertical_, *horizontal_, *angle_, *scale_;
    QSpinBox* gridSize_;
    QToolButton* gridColorButton_;
    QColor gridColor_{128, 128, 128};
    QPointF gridOffset_;
    bool loading_ = false;
};

// L'image corrigée, la grille, et les gestes des outils
class LensView : public QWidget {
public:
    explicit LensView(LensDialog* dlg) : dlg_(dlg)
    {
        setObjectName(QStringLiteral("lensView"));
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setMinimumSize(480, 360);
        setAttribute(Qt::WA_OpaquePaintEvent);
    }
    QPointF toView(QPointF doc) const { return origin_ + doc * scale_; }
    QPointF toDoc(QPointF v) const { return (v - origin_) / scale_; }
    void fit()
    {
        const QSize doc = dlg_->docSize();
        if (doc.isEmpty() || width() < 10) return;
        scale_ = std::min({(width() - 20.0) / doc.width(), (height() - 20.0) / doc.height(), 1.0});
        origin_ = QPointF((width() - doc.width() * scale_) / 2, (height() - doc.height() * scale_) / 2);
        update();
    }
    void zoomAt(QPointF at, double factor)
    {
        const QPointF doc = toDoc(at);
        scale_ = std::clamp(scale_ * factor, 0.02, 32.0);
        origin_ = at - doc * scale_;
        update();
    }
    double scale() const { return scale_; }

    // Pour les tests : un geste de l'outil actif, en points du document
    void dragDoc(QPointF from, QPointF to)
    {
        press(from);
        move(to);
        release(to);
    }

protected:
    void resizeEvent(QResizeEvent*) override
    {
        if (!moved_) fit();
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), palette().color(QPalette::Window).darker(115));
        const QSize doc = dlg_->docSize();
        const QRectF target(origin_, QSizeF(doc) * scale_);
        // Damier sous la transparence
        p.save();
        p.setClipRect(target);
        const int c = 8;
        for (int y = static_cast<int>(target.top()); y < target.bottom(); y += c)
            for (int x = static_cast<int>(target.left()); x < target.right(); x += c)
                p.fillRect(x, y, c, c, ((x / c + y / c) & 1) ? QColor(204, 204, 204) : Qt::white);
        p.restore();
        p.setRenderHint(QPainter::SmoothPixmapTransform, screenzoom::smooth(screenzoom::shown(scale_, *this)));
        p.drawImage(target, dlg_->image());
        // Grille : pas en pixels du document, décalée par l'outil Déplacement de la grille
        if (dlg_->showGrid()) {
            p.save();
            p.setClipRect(target);
            p.setPen(QPen(dlg_->gridColor(), 1));
            const double step = std::max(2, dlg_->gridSize()) * scale_;
            const QPointF off = dlg_->gridOffset() * scale_;
            double x0 = target.left() + std::fmod(off.x(), step);
            double y0 = target.top() + std::fmod(off.y(), step);
            if (x0 > target.left()) x0 -= step;
            if (y0 > target.top()) y0 -= step;
            for (double x = x0; x < target.right(); x += step) p.drawLine(QPointF(x, target.top()), QPointF(x, target.bottom()));
            for (double y = y0; y < target.bottom(); y += step) p.drawLine(QPointF(target.left(), y), QPointF(target.right(), y));
            p.restore();
        }
        // Ligne de l'outil Redressement
        if (line_) {
            p.setPen(QPen(Qt::white, 1, Qt::DashLine));
            p.drawLine(toView(line_->first), toView(line_->second));
        }
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        setFocus();
        if (e->button() != Qt::LeftButton) return;
        if (space_ || dlg_->tool() == LensTool::Hand) {
            panFrom_ = e->position();
            return;
        }
        if (dlg_->tool() == LensTool::Zoom) {
            zoomAt(e->position(), (e->modifiers() & Qt::AltModifier) ? 0.5 : 2.0);
            moved_ = true;
            return;
        }
        press(toDoc(e->position()));
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (panFrom_) {
            origin_ += e->position() - *panFrom_;
            panFrom_ = e->position();
            moved_ = true;
            update();
            return;
        }
        if (e->buttons() & Qt::LeftButton) move(toDoc(e->position()));
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (panFrom_) {
            panFrom_.reset();
            return;
        }
        if (e->button() == Qt::LeftButton) release(toDoc(e->position()));
    }
    void wheelEvent(QWheelEvent* e) override
    {
        zoomAt(e->position(), e->angleDelta().y() > 0 ? 1.25 : 0.8);
        moved_ = true;
    }
    void keyPressEvent(QKeyEvent* e) override
    {
        if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
            space_ = true;
            setCursor(Qt::OpenHandCursor);
            return;
        }
        QWidget::keyPressEvent(e);
    }
    void keyReleaseEvent(QKeyEvent* e) override
    {
        if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
            space_ = false;
            unsetCursor();
            return;
        }
        QWidget::keyReleaseEvent(e);
    }

private:
    void press(QPointF doc)
    {
        start_ = doc;
        switch (dlg_->tool()) {
        case LensTool::RemoveDistortion: startValue_ = dlg_->distortion(); break;
        case LensTool::Straighten: line_ = std::pair{doc, doc}; break;
        case LensTool::MoveGrid: gridStart_ = dlg_->gridOffset(); break;
        default: break;
        }
    }
    void move(QPointF doc)
    {
        if (!start_) return;
        switch (dlg_->tool()) {
        case LensTool::RemoveDistortion: dlg_->distortionDrag(*start_, doc, startValue_); break;
        case LensTool::Straighten:
            line_->second = doc;
            update();
            break;
        case LensTool::MoveGrid:
            dlg_->gridOffset() = gridStart_ + (doc - *start_);
            update();
            break;
        default: break;
        }
    }
    void release(QPointF doc)
    {
        if (!start_) return;
        move(doc);
        if (dlg_->tool() == LensTool::Straighten && line_) {
            if (QLineF(line_->first, line_->second).length() > 2) dlg_->straighten(line_->first, line_->second);
            line_.reset();
            update();
        }
        start_.reset();
    }

    LensDialog* dlg_;
    double scale_ = 1;
    QPointF origin_;
    bool moved_ = false, space_ = false;
    std::optional<QPointF> panFrom_, start_;
    std::optional<std::pair<QPointF, QPointF>> line_;
    double startValue_ = 0;
    QPointF gridStart_;
};

LensDialog::LensDialog(QWidget* parent, Session* session, const img::Plane& target) : QDialog(parent)
{
    gCurrent = this;
    setWindowTitle(tr("Correction de l'objectif"));
    setObjectName(QStringLiteral("lensDialog"));
    bounds_ = session->doc().bounds();

    // Le calque cible, réduit à 1,5 Mpx au plus pour l'aperçu (le calcul est le même à toute échelle)
    {
        const double s = std::min(1.0, std::sqrt(1'500'000.0 / (static_cast<double>(bounds_.w) * bounds_.h)));
        pw_ = std::max(1, static_cast<int>(std::lround(bounds_.w * s)));
        ph_ = std::max(1, static_cast<int>(std::lround(bounds_.h * s)));
        source_.resize(size_t(pw_) * ph_ * 4);
        if (pw_ == bounds_.w && ph_ == bounds_.h) {
            target.pixels.readRect(bounds_.translated(-target.x, -target.y), source_.data(), std::ptrdiff_t(pw_) * 4);
        } else {
            // Le tampon de travail reste limité à une ligne, même pour un PSB très large.
            proxyScale_ = double(pw_) / bounds_.w;
            std::vector<uint8_t> row(size_t(bounds_.w) * 4);
            std::vector<uint64_t> acc(size_t(pw_) * 4);
            const auto edge = [](int i, int extent, int reduced) { return int(int64_t(i) * extent / reduced); };
            for (int y = 0; y < ph_; ++y) {
                std::fill(acc.begin(), acc.end(), 0);
                const int y0 = edge(y, bounds_.h, ph_), y1 = edge(y + 1, bounds_.h, ph_);
                for (int yy = y0; yy < y1; ++yy) {
                    target.pixels.readRect({-target.x, yy - target.y, bounds_.w, 1}, row.data(), std::ptrdiff_t(bounds_.w) * 4);
                    for (int x = 0; x < pw_; ++x) {
                        const int x0 = edge(x, bounds_.w, pw_), x1 = edge(x + 1, bounds_.w, pw_);
                        for (int xx = x0; xx < x1; ++xx)
                            for (int c = 0; c < 4; ++c) acc[4 * x + c] += row[4 * xx + c];
                    }
                }
                for (int x = 0; x < pw_; ++x) {
                    const uint64_t n = uint64_t(y1 - y0) * (edge(x + 1, bounds_.w, pw_) - edge(x, bounds_.w, pw_));
                    for (int c = 0; c < 4; ++c) source_[(size_t(y) * pw_ + x) * 4 + c] = uint8_t((acc[4 * x + c] + n / 2) / n);
                }
            }
        }
        shown_ = source_;
        image_ = QImage(shown_.data(), pw_, ph_, pw_ * 4, QImage::Format_RGBA8888_Premultiplied);
    }

    auto* root = new QHBoxLayout(this);

    // Outils, à gauche, dans l'ordre de Photoshop
    auto* toolCol = new QVBoxLayout;
    tools_ = new QButtonGroup(this);
    struct ToolDef {
        LensTool tool;
        const char* name;
        const char* icon;
        const char* key;
        const char* object;
    };
    static const ToolDef defs[] = {
        {LensTool::RemoveDistortion, QT_TR_NOOP("Outil Suppression de la déformation"), "circle-dashed", "D", "lensRemoveDistortionTool"},
        {LensTool::Straighten, QT_TR_NOOP("Outil Redressement"), "ruler", "A", "lensStraightenTool"},
        {LensTool::MoveGrid, QT_TR_NOOP("Outil Déplacement de la grille"), "grid-3x3", "M", "lensMoveGridTool"},
        {LensTool::Hand, QT_TR_NOOP("Outil Main"), "hand", "H", "lensHandTool"},
        {LensTool::Zoom, QT_TR_NOOP("Outil Zoom"), "zoom-in", "Z", "lensZoomTool"},
    };
    for (const ToolDef& d : defs) {
        auto* b = new QToolButton;
        b->setObjectName(QString::fromLatin1(d.object));
        b->setIcon(icons::get(QString::fromLatin1(d.icon)));
        b->setToolTip(tr(d.name) + QStringLiteral(" (") + QString::fromLatin1(d.key) + QStringLiteral(")"));
        b->setShortcut(QKeySequence(QString::fromLatin1(d.key)));
        b->setCheckable(true);
        b->setAutoRaise(true);
        tools_->addButton(b, static_cast<int>(d.tool));
        toolCol->addWidget(b);
    }
    tools_->button(0)->setChecked(true);
    connect(tools_, &QButtonGroup::idClicked, this, [this](int id) { setTool(static_cast<LensTool>(id)); });
    toolCol->addStretch();
    root->addLayout(toolCol);

    // Vue et, dessous, le zoom, l'aperçu et la grille
    auto* centre = new QVBoxLayout;
    view_ = new LensView(this);
    centre->addWidget(view_, 1);
    auto* under = new QHBoxLayout;
    auto* zoomOut = new QToolButton;
    zoomOut->setIcon(icons::get(QStringLiteral("zoom-out")));
    zoomOut->setToolTip(tr("Zoom arrière"));
    auto* zoomIn = new QToolButton;
    zoomIn->setIcon(icons::get(QStringLiteral("zoom-in")));
    zoomIn->setToolTip(tr("Zoom avant"));
    connect(zoomOut, &QToolButton::clicked, this, [this] { view_->zoomAt(QPointF(view_->width() / 2.0, view_->height() / 2.0), 0.8); });
    connect(zoomIn, &QToolButton::clicked, this, [this] { view_->zoomAt(QPointF(view_->width() / 2.0, view_->height() / 2.0), 1.25); });
    under->addWidget(zoomOut);
    under->addWidget(zoomIn);
    under->addSpacing(12);
    preview_ = new QCheckBox(tr("Aperçu"));
    preview_->setObjectName(QStringLiteral("lensPreview"));
    preview_->setChecked(true);
    under->addWidget(preview_);
    grid_ = new QCheckBox(tr("Afficher la grille"));
    grid_->setObjectName(QStringLiteral("lensShowGrid"));
    under->addWidget(grid_);
    under->addWidget(new QLabel(tr("Taille :")));
    gridSize_ = new QSpinBox;
    gridSize_->setObjectName(QStringLiteral("lensGridSize"));
    gridSize_->setRange(4, 1000);
    gridSize_->setValue(16);
    under->addWidget(gridSize_);
    under->addWidget(new QLabel(tr("Couleur :")));
    gridColorButton_ = new QToolButton;
    gridColorButton_->setObjectName(QStringLiteral("lensGridColor"));
    gridColorButton_->setFixedSize(36, 18);
    const auto paintSwatch = [this] { gridColorButton_->setStyleSheet(QStringLiteral("background:%1;border:1px solid #777;").arg(gridColor_.name())); };
    paintSwatch();
    connect(gridColorButton_, &QToolButton::clicked, this, [this, paintSwatch] {
        const auto show = [this, paintSwatch](const QColor& c) { // PhotoCraft #9886
            gridColor_ = c;
            paintSwatch();
            view_->update();
        };
        if (const QColor c = ColorPickerDialog::getColor(gridColor_, this, tr("Couleur de la grille"), show); c.isValid()) show(c);
    });
    under->addWidget(gridColorButton_);
    under->addStretch();
    centre->addLayout(under);
    root->addLayout(centre, 1);
    connect(preview_, &QCheckBox::toggled, this, [this] { refresh(); });
    connect(grid_, &QCheckBox::toggled, view_, qOverload<>(&QWidget::update));
    connect(gridSize_, &QSpinBox::valueChanged, view_, qOverload<>(&QWidget::update));

    // À droite : OK et Annuler en haut, puis les deux onglets
    auto* side = new QVBoxLayout;
    auto* okRow = new QHBoxLayout;
    okRow->addStretch();
    auto* ok = new QPushButton(tr("OK"));
    ok->setDefault(true);
    auto* cancel = new QPushButton(tr("Annuler"));
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    okRow->addWidget(ok);
    okRow->addWidget(cancel);
    side->addLayout(okRow);
    auto* tabs = new QTabWidget;
    tabs->setObjectName(QStringLiteral("lensTabs"));
    side->addWidget(tabs, 1);
    root->addLayout(side);

    // Onglet Correction automatique
    auto* autoPage = new QWidget;
    auto* autoLayout = new QVBoxLayout(autoPage);
    auto* corr = new QGroupBox(tr("Correction"));
    auto* corrLayout = new QGridLayout(corr);
    autoDistortion_ = new QCheckBox(tr("Déformation géométrique"));
    autoDistortion_->setObjectName(QStringLiteral("lensAutoDistortion"));
    autoCa_ = new QCheckBox(tr("Aberration chromatique"));
    autoCa_->setObjectName(QStringLiteral("lensAutoCa"));
    autoVignette_ = new QCheckBox(tr("Vignetage"));
    autoVignette_->setObjectName(QStringLiteral("lensAutoVignette"));
    for (QCheckBox* b : {autoDistortion_, autoCa_, autoVignette_}) b->setChecked(true);
    autoScale_ = new QCheckBox(tr("Mise à l'échelle auto de l'image"));
    autoScale_->setObjectName(QStringLiteral("lensAutoScale"));
    autoScale_->setChecked(true);
    edge_ = new QComboBox;
    edge_->setObjectName(QStringLiteral("lensEdge"));
    edge_->addItems({tr("Extension du contour"), tr("Transparence"), tr("Couleur noire"), tr("Couleur blanche")});
    edge_->setCurrentIndex(1);
    corrLayout->addWidget(autoDistortion_, 0, 0, 1, 2);
    corrLayout->addWidget(autoCa_, 1, 0, 1, 2);
    corrLayout->addWidget(autoVignette_, 2, 0, 1, 2);
    corrLayout->addWidget(autoScale_, 3, 0, 1, 2);
    corrLayout->addWidget(new QLabel(tr("Contour :")), 4, 0);
    corrLayout->addWidget(edge_, 4, 1);
    autoLayout->addWidget(corr);
    const auto* layer = session->doc().activeLayer();
    const auto camera = layer && layer->smart && layer->smart->raw ? img::rawCameraInfo(*layer->smart->raw->bytes)
                                                                  : cameraInfoForFile(session->path());
    camera_ = camera;
    const std::string metadata[] = {camera.make, camera.model, camera.lensModel};
    auto* search = new QGroupBox(tr("Critères de recherche"));
    auto* searchLayout = new QGridLayout(search);
    const QString labels[] = {tr("Fabricant de l'appareil"), tr("Modèle d'appareil"), tr("Modèle d'objectif")};
    for (int i = 0; i < 3; ++i) {
        auto* combo = criteria_[i] = new QComboBox;
        combo->setObjectName(QStringLiteral("lensExif%1").arg(i));
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setAccessibleName(labels[i]);
        if (!metadata[i].empty()) combo->setToolTip(QString::fromStdString(metadata[i]));
        connect(combo, &QComboBox::currentIndexChanged, this, [this, i] { filterProfiles(i + 1); });
        searchLayout->addWidget(new QLabel(labels[i]), i * 2, 0);
        searchLayout->addWidget(combo, i * 2 + 1, 0);
    }
    QStringList exif;
    for (const auto& text : metadata)
        if (!text.empty()) exif << QString::fromStdString(text);
    if (!exif.isEmpty()) {
        auto* summary = new QLabel;
        const QString values = exif.join(QStringLiteral(" · "));
        summary->setTextFormat(Qt::PlainText);
        summary->setText(summary->fontMetrics().elidedText(values, Qt::ElideRight, 280));
        summary->setToolTip(values);
        searchLayout->addWidget(summary, 6, 0);
    }
    autoLayout->addWidget(search);
    auto* profBox = new QGroupBox(tr("Profils d'objectif"));
    auto* profLayout = new QVBoxLayout(profBox);
    profiles_ = new QListWidget;
    profiles_->setObjectName(QStringLiteral("lensProfiles"));
    profiles_->addItem(tr("Aucun"));
    auto addProfile = [this](const img::LensProfile& p, double focal, const QByteArray& xml = {}, const QString& prefix = {}) {
        if (!xml.isEmpty())
            for (int i = 1; i < profiles_->count(); ++i)
                if (profiles_->item(i)->data(Qt::UserRole + 1).toByteArray() == xml) return i;
        available_.push_back({p, camera_});
        auto* item = new QListWidgetItem(prefix + QString::fromStdString(p.name), profiles_);
        item->setData(Qt::UserRole, focal);
        item->setData(Qt::UserRole + 1, xml);
        item->setData(Qt::UserRole + 2, QStringList{QString::fromStdString(p.make), QString::fromStdString(p.model), QString::fromStdString(p.lens)});
        return profiles_->row(item);
    };
    for (const int f : kFocals) addProfile(img::genericLensProfile(f), f);
    int initial = 0;
    if (camera.bestFocal() > 0) {
        auto p = img::genericLensProfile(camera.bestFocal());
        p.make = camera.make;
        p.model = camera.model;
        p.lens = camera.lensModel;
        initial = addProfile(p, camera.bestFocal(), {}, QStringLiteral("EXIF · "));
    }
    // Rouvrir seulement les profils locaux choisis par l'utilisateur. Chaque photo a ses propres EXIF.
    const auto recentKey = QStringLiteral("lens/recentProfiles");
    const auto loadProfile = [addProfile, camera](const QString& path) {
        const auto xml = lensProfileBytes(path);
        auto profile = readLensProfile(xml, camera);
        if (!profile) return -1;
        if (profile->name == "LCP") profile->name = QFileInfo(path).completeBaseName().toStdString();
        return addProfile(*profile, 0, xml);
    };
    for (const auto& path : QSettings().value(recentKey).toStringList().mid(0, 16))
        if (QFileInfo(path).isFile()) loadProfile(path);
    filterProfiles();
    profiles_->setCurrentRow(initial);
    profLayout->addWidget(profiles_);
    auto* load = new QPushButton(QObject::tr("Choisir un profil d’objectif"));
    load->setObjectName("lensLoadProfile");
    connect(load, &QPushButton::clicked, this, [this, loadProfile, recentKey] {
        const auto paths = QFileDialog::getOpenFileNames(this, windowTitle(), {}, QObject::tr("Profils d’objectif (*.lcp *.LCP)"));
        if (paths.isEmpty()) return;
        QSettings prefs;
        auto recent = prefs.value(recentKey).toStringList();
        QStringList skipped;
        int first = -1;
        for (auto it = paths.crbegin(); it != paths.crend(); ++it) {
            const int row = loadProfile(*it);
            if (row < 0) { skipped << QFileInfo(*it).fileName(); continue; }
            recent.removeAll(*it);
            recent.prepend(*it);
            first = row;
        }
        if (first >= 0) {
            prefs.setValue(recentKey, recent.mid(0, 16));
            selectProfile(first);
        }
        if (!skipped.isEmpty())
            QMessageBox::warning(this, windowTitle(), QObject::tr("Profil LCP non pris en charge ou illisible.") + QLatin1Char('\n') + skipped.join(QLatin1Char('\n')));
    });
    profLayout->addWidget(load);
    auto* online = new QPushButton(tr("Rechercher en ligne"));
    online->setObjectName("lensOnline");
    online->setToolTip(tr("Rechercher dans le catalogue Lensfun. La photo et ses données EXIF restent sur cet ordinateur."));
    connect(online, &QPushButton::clicked, this, [this, addProfile] {
        const auto xml = lensfun::choose(this, camera_);
        if (xml.isEmpty()) return;
        const auto p = readLensProfile(xml, camera_);
        if (!p) {
            QMessageBox::warning(this, windowTitle(), tr("Ce profil Lensfun ne peut pas être appliqué."));
            return;
        }
        selectProfile(addProfile(*p, 0, xml));
    });
    profLayout->addWidget(online);
    autoLayout->addWidget(profBox, 1);
    tabs->addTab(autoPage, tr("Correction automatique"));

    // Onglet Personnalisé
    auto* customPage = new QWidget;
    auto* custom = new QVBoxLayout(customPage);
    auto* settingsRow = new QHBoxLayout;
    settingsRow->addWidget(new QLabel(tr("Paramètres :")));
    settings_ = new QComboBox;
    settings_->setObjectName(QStringLiteral("lensSettings"));
    settings_->addItems({tr("Par défaut"), tr("Correction précédente"), tr("Personnalisé")});
    if (auto* model = qobject_cast<QStandardItemModel*>(settings_->model())) model->item(1)->setEnabled(previousCorrection().has_value()); // grisé sans correction précédente
    settingsRow->addWidget(settings_, 1);
    auto* options = new QToolButton;
    options->setObjectName("lensPresetMenu");
    options->setText(QStringLiteral("…"));
    options->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(options);
    options->setMenu(menu);
    settingsRow->addWidget(options);
    custom->addLayout(settingsRow);
    const auto group = [custom](const QString& title) {
        auto* box = new QGroupBox(title);
        auto* g = new QGridLayout(box);
        g->setColumnStretch(0, 1);
        custom->addWidget(box);
        return g;
    };
    QGridLayout* geo = group(tr("Géométrie"));
    distortion_ = slider(geo, 0, tr("Supprimer la déformation"), -100, 100, 0, QStringLiteral("lensDistortion"));
    QGridLayout* ca = group(tr("Aberration chromatique"));
    redCyan_ = slider(ca, 0, tr("Corriger la frange rouge/cyan"), -100, 100, 0, QStringLiteral("lensRedCyan"));
    greenMagenta_ = slider(ca, 2, tr("Corriger la frange vert/magenta"), -100, 100, 0, QStringLiteral("lensGreenMagenta"));
    blueYellow_ = slider(ca, 4, tr("Corriger la frange bleu/jaune"), -100, 100, 0, QStringLiteral("lensBlueYellow"));
    QGridLayout* vig = group(tr("Vignetage"));
    vigAmount_ = slider(vig, 0, tr("Quantité"), -100, 100, 0, QStringLiteral("lensVignetteAmount"), tr("plus sombre"), tr("plus clair"));
    vigMid_ = slider(vig, 3, tr("Milieu"), 0, 100, 50, QStringLiteral("lensVignetteMidpoint"));
    QGridLayout* tr_ = group(tr("Transformer"));
    vertical_ = slider(tr_, 0, tr("Perspective verticale"), -100, 100, 0, QStringLiteral("lensVertical"));
    horizontal_ = slider(tr_, 2, tr("Perspective horizontale"), -100, 100, 0, QStringLiteral("lensHorizontal"));
    auto* angleRow = new QHBoxLayout;
    angleRow->addWidget(new QLabel(tr("Angle :")));
    angleRow->addStretch();
    auto* dial = new AngleDial;
    dial->setObjectName(QStringLiteral("lensAngleDial"));
    angleRow->addWidget(dial);
    tr_->addLayout(angleRow, 4, 0);
    angle_ = new QDoubleSpinBox;
    angle_->setObjectName(QStringLiteral("lensAngle"));
    angle_->setRange(-360, 360);
    angle_->setDecimals(2);
    angle_->setSuffix(QStringLiteral(" °"));
    angle_->setWrapping(true);
    // La rotation de l'image est horaire, les angles du cadran sont trigonométriques.
    connect(angle_, &QDoubleSpinBox::valueChanged, dial, [dial](double value) { dial->setAngle(-value); });
    connect(dial, &AngleDial::moved, angle_, [this](double value) {
        double angle = angle_->value() + std::remainder(-value - angle_->value(), 360.);
        if (std::abs(angle) > 360.) angle = std::remainder(angle, 360.);
        angle_->setValue(angle);
    });
    tr_->addWidget(angle_, 4, 1);
    scale_ = slider(tr_, 5, tr("Échelle"), 50, 150, 100, QStringLiteral("lensScale"));
    scale_->setSuffix(QStringLiteral(" %"));
    scale_->setDecimals(0);
    connect(angle_, &QDoubleSpinBox::valueChanged, this, [this] { markCustom(); refresh(); });
    custom->addStretch();
    tabs->addTab(customPage, tr("Personnalisé"));
    tabs->setCurrentIndex(1);

    for (QCheckBox* b : {autoDistortion_, autoCa_, autoVignette_, autoScale_}) connect(b, &QCheckBox::toggled, this, [this] { refresh(); });
    connect(edge_, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    connect(profiles_, &QListWidget::currentRowChanged, this, [this] { refresh(); });
    const auto applyPreset = [this, addProfile](const LensPreset& preset) {
        const auto& c = preset.correction;
        int row = 0;
        if (c.profile) {
            for (int i = 1; i < profiles_->count(); ++i) {
                const auto* item = profiles_->item(i);
                if (item->data(Qt::UserRole).toDouble() == preset.genericFocal && item->data(Qt::UserRole + 1).toByteArray() == preset.xml) {
                    row = i;
                    break;
                }
            }
            if (!row) row = addProfile(*c.profile, preset.genericFocal, preset.xml);
            available_[size_t(row - 1)] = {*c.profile, camera_};
        }
        loading_ = true;
        selectProfile(row);
        autoDistortion_->setChecked(c.correctDistortion);
        autoCa_->setChecked(c.correctCa);
        autoVignette_->setChecked(c.correctVignette);
        autoScale_->setChecked(preset.autoScale);
        edge_->setCurrentIndex(int(c.edge));
        setValues(c);
    };
    applyPreset_ = applyPreset;
    connect(settings_, &QComboBox::activated, this, [this, applyPreset, camera](int i) {
        if (i == 0) setValues(img::LensCorrection{});
        else if (i == 1 && previousCorrection()) {
            auto last = *previousCorrection();
            if (!last.xml.isEmpty()) last.correction.profile = readLensProfile(last.xml, camera);
            applyPreset(last);
        }
    });
    connect(menu->addAction(tr("Charger les paramètres…")), &QAction::triggered, this, [this, applyPreset, camera] {
        const auto path = QFileDialog::getOpenFileName(this, tr("Charger les paramètres"), {}, tr("Correction de l’objectif (*.json)"));
        if (path.isEmpty()) return;
        QFile file(path);
        const auto saved = file.open(QIODevice::ReadOnly) ? decodeLensPreset(file.read(8 * 1024 * 1024 + 1), camera) : std::nullopt;
        if (!saved) { QMessageBox::warning(this, windowTitle(), tr("Préréglage de correction illisible.")); return; }
        applyPreset(*saved);
        settings_->setCurrentIndex(2);
    });
    connect(menu->addAction(tr("Enregistrer les paramètres…")), &QAction::triggered, this, [this] {
        auto path = QFileDialog::getSaveFileName(this, tr("Enregistrer les paramètres"), {}, tr("Correction de l’objectif (*.json)"));
        if (path.isEmpty()) return;
        const QString chosen = path;
        if (!path.endsWith(".json", Qt::CaseInsensitive)) path += ".json";
        if (!mayReplace(this, chosen, path)) return;
        QSaveFile file(path);
        const auto bytes = encodeLensPreset(preset());
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
            QMessageBox::warning(this, windowTitle(), file.errorString());
    });

    // Réglages de la grille retenus
    QSettings st;
    grid_->setChecked(st.value(QStringLiteral("lens/showGrid"), false).toBool());
    gridSize_->setValue(st.value(QStringLiteral("lens/gridSize"), 16).toInt());
    gridColor_ = QColor(st.value(QStringLiteral("lens/gridColor"), QStringLiteral("#808080")).toString());
    paintSwatch();
    connect(this, &QDialog::finished, this, [this] {
        QSettings s;
        s.setValue(QStringLiteral("lens/showGrid"), grid_->isChecked());
        s.setValue(QStringLiteral("lens/gridSize"), gridSize_->value());
        s.setValue(QStringLiteral("lens/gridColor"), gridColor_.name());
    });
    resize(1100, 720);
}

QDoubleSpinBox* LensDialog::slider(QGridLayout* grid, int row, const QString& label, double min, double max, double value, const QString& name,
                                   const QString& left, const QString& right)
{
    auto* field = new QDoubleSpinBox;
    field->setObjectName(name);
    field->setDecimals(2);
    field->setRange(min, max);
    field->setValue(value);
    field->setAccessibleName(label);
    auto* s = new QSlider(Qt::Horizontal);
    s->setRange(static_cast<int>(min * 100), static_cast<int>(max * 100));
    s->setValue(static_cast<int>(value * 100));
    connect(s, &QSlider::valueChanged, field, [field](int v) { field->setValue(v / 100.0); });
    connect(field, &QDoubleSpinBox::valueChanged, s, [s](double v) {
        const QSignalBlocker block(s);
        s->setValue(static_cast<int>(std::lround(v * 100)));
    });
    connect(field, &QDoubleSpinBox::valueChanged, this, [this] {
        markCustom();
        refresh();
    });
    grid->addWidget(new QLabel(label), row, 0);
    grid->addWidget(field, row, 1);
    grid->addWidget(s, row + 1, 0, 1, 2);
    if (!left.isEmpty()) {
        auto* ends = new QHBoxLayout;
        ends->addWidget(new QLabel(left));
        ends->addStretch();
        ends->addWidget(new QLabel(right));
        grid->addLayout(ends, row + 2, 0, 1, 2);
    }
    return field;
}

void LensDialog::filterProfiles(int from)
{
    // Les critères sont liés. Un changement de fabricant actualise les appareils et les objectifs.
    for (int col = from; col <= 3; ++col) {
        QStringList choices;
        for (int i = 1; i < profiles_->count(); ++i) {
            auto* item = profiles_->item(i);
            const auto tags = item->data(Qt::UserRole + 2).toStringList();
            bool matches = true;
            for (int j = 0; j < col && matches; ++j)
                if (criteria_[j]->currentIndex() > 0) matches = !tags[j].compare(criteria_[j]->currentText(), Qt::CaseInsensitive);
            if (col == 3) item->setHidden(!matches);
            else if (matches && !tags[col].isEmpty() && !choices.contains(tags[col], Qt::CaseInsensitive)) choices << tags[col];
        }
        if (col == 3) break;
        auto* combo = criteria_[col];
        const QSignalBlocker block(combo);
        choices.sort(Qt::CaseInsensitive);
        combo->clear();
        combo->addItem(tr("Tout"));
        combo->addItems(choices);
        combo->setEnabled(!choices.isEmpty());
    }
    if (profiles_->currentItem() && profiles_->currentItem()->isHidden()) profiles_->setCurrentRow(0);
}

void LensDialog::selectProfile(int row)
{
    filterProfiles();
    profiles_->setCurrentRow(row);
    profiles_->scrollToItem(profiles_->currentItem());
}

void LensDialog::markCustom()
{
    if (!loading_) settings_->setCurrentIndex(2);
}

void LensDialog::setValues(const img::LensCorrection& lc)
{
    loading_ = true;
    distortion_->setValue(lc.distortion);
    redCyan_->setValue(lc.redCyan);
    greenMagenta_->setValue(lc.greenMagenta);
    blueYellow_->setValue(lc.blueYellow);
    vigAmount_->setValue(lc.vignetteAmount);
    vigMid_->setValue(lc.vignetteMidpoint);
    vertical_->setValue(lc.vertical);
    horizontal_->setValue(lc.horizontal);
    angle_->setValue(lc.angle);
    scale_->setValue(lc.scale);
    loading_ = false;
    refresh();
}

img::LensCorrection LensDialog::settings() const
{
    img::LensCorrection lc;
    const int row = profiles_->currentRow();
    if (row > 0 && row <= static_cast<int>(available_.size())) lc.profile = available_[size_t(row - 1)].profile;
    lc.correctDistortion = autoDistortion_->isChecked();
    lc.correctCa = autoCa_->isChecked();
    lc.correctVignette = autoVignette_->isChecked();
    lc.distortion = distortion_->value();
    lc.redCyan = redCyan_->value();
    lc.greenMagenta = greenMagenta_->value();
    lc.blueYellow = blueYellow_->value();
    lc.vignetteAmount = vigAmount_->value();
    lc.vignetteMidpoint = vigMid_->value();
    lc.vertical = vertical_->value();
    lc.horizontal = horizontal_->value();
    lc.angle = angle_->value();
    lc.scale = scale_->value();
    lc.edge = static_cast<img::LensEdge>(edge_->currentIndex());
    // Mise à l'échelle auto : agrandit juste assez pour que les bords ne montrent plus le contour
    if (autoScale_->isChecked() && lc.edge != img::LensEdge::Extension && !lc.identity()) lc.scale = img::lensAutoScale(lc, {0, 0, pw_, ph_});
    return lc;
}

LensPreset LensDialog::preset() const
{
    LensPreset out;
    out.correction = settings();
    out.correction.scale = scale_->value();
    out.autoScale = autoScale_->isChecked();
    if (const auto* item = profiles_->currentItem()) {
        out.genericFocal = item->data(Qt::UserRole).toDouble();
        out.xml = item->data(Qt::UserRole + 1).toByteArray();
    }
    return out;
}

// Un filtre dynamique doit reproduire la calibration choisie, même après un passage par .imagine
// ou si la photo d'origine n'est plus là. Ne garder ni chemin, ni identifiant de l'appareil.
std::string LensDialog::capture() const
{
    const auto p = preset();
    auto json = QJsonDocument::fromJson(encodeLensPreset(p)).object();
    json["appliedScale"] = settings().scale;
    if (!p.xml.isEmpty() && profiles_->currentRow() > 0) {
        const auto& camera = available_[size_t(profiles_->currentRow() - 1)].calibration;
        json["focal"] = camera.focal > 0 ? camera.focal : camera.focal35;
        if (p.xml.startsWith("<lens ")) {
            json["focal"] = camera.focal;
            json["focal35"] = camera.focal35;
        }
        json["fNumber"] = camera.fNumber;
        json["distance"] = std::min(camera.subjectDistance, 1.e9);
    }
    return "l:" + QJsonDocument(json).toJson(QJsonDocument::Compact).toStdString();
}

std::optional<LensPreset> recordedPreset(const std::vector<std::string>& values, img::CameraInfo* camera)
{
    if (values.empty() || !values.front().starts_with("l:") || values.front().size() > (8u << 20)) return {};
    const auto json = QByteArray::fromRawData(values.front().data() + 2, qsizetype(values.front().size() - 2));
    const auto info = QJsonDocument::fromJson(json).object();
    const double scale = info["appliedScale"].toDouble();
    if (scale < 50 || scale > 500) return {};
    img::CameraInfo source;
    source.focal = info["focal"].toDouble();
    source.focal35 = info["focal35"].toDouble();
    source.fNumber = info["fNumber"].toDouble();
    source.subjectDistance = info["distance"].toDouble();
    auto p = decodeLensPreset(json, source);
    if (p) {
        if (!camera) p->correction.scale = scale;
        else if (!p->xml.isEmpty()) *camera = source;
    }
    return p;
}

bool LensDialog::restore(const std::vector<std::string>& values)
{
    img::CameraInfo recorded = camera_;
    auto p = recordedPreset(values, &recorded);
    if (!p) return false;
    applyPreset_(*p);
    if (!p->xml.isEmpty() && profiles_->currentRow() > 0)
        available_[size_t(profiles_->currentRow() - 1)].calibration = std::move(recorded);
    settings_->setCurrentIndex(2);
    return true;
}

FilterFn lensFilter(const img::LensCorrection& lc)
{
    return {[lc](img::FloatImage& px, int w, int h, int, int) { img::lensCorrectStraight(px, w, h, lc); }, img::FilterReach::Canvas, img::lensExact(lc)};
}

void LensDialog::refresh()
{
    if (loading_) return;
    const img::LensCorrection lc = settings();
    if (preview_->isChecked() && !lc.identity()) img::lensCorrect(source_.data(), pw_, ph_, lc, shown_.data());
    else shown_ = source_;
    image_ = QImage(shown_.data(), pw_, ph_, pw_ * 4, QImage::Format_RGBA8888_Premultiplied);
    view_->update();
}

void LensDialog::setTool(LensTool t)
{
    tool_ = t;
    if (QAbstractButton* b = tools_->button(static_cast<int>(t))) b->setChecked(true);
    view_->setCursor(t == LensTool::Hand ? Qt::OpenHandCursor : t == LensTool::Zoom ? Qt::PointingHandCursor : Qt::CrossCursor);
}

void LensDialog::distortionDrag(QPointF from, QPointF to, double startValue)
{
    // Vers l'extérieur : valeur positive ; vers le centre : négative. Une demi-diagonale tirée vaut 100.
    const QPointF c(bounds_.w / 2.0, bounds_.h / 2.0);
    const double half = std::hypot(bounds_.w, bounds_.h) / 2;
    const double d = (QLineF(c, to).length() - QLineF(c, from).length()) / half * 100;
    distortion_->setValue(std::clamp(startValue + d, -100.0, 100.0));
}

void LensDialog::straighten(QPointF a, QPointF b)
{
    double v = angle_->value() + img::straightenAngle({a.x(), a.y()}, {b.x(), b.y()});
    while (v > 360) v -= 360;
    while (v < -360) v += 360;
    angle_->setValue(v);
}

} // namespace

QDialog* currentLensDialog() { return gCurrent; }

std::string captureLensCorrection() { return gCurrent ? gCurrent->capture() : std::string(); }

bool restoreLensCorrection(const std::vector<std::string>& values) { return gCurrent && gCurrent->restore(values); }

std::optional<FilterFn> recordedLensCorrection(const std::vector<std::string>& values)
{
    if (auto p = recordedPreset(values, nullptr)) return lensFilter(p->correction);
    return {};
}

img::LensCorrection currentLensSettings() { return gCurrent ? gCurrent->settings() : img::LensCorrection{}; }

std::optional<LastFilter> runLensCorrection(QWidget* parent, Session* session)
{
    if (!session->canAdjust()) return std::nullopt;
    const auto target = session->filterInput();
    if (!target) return std::nullopt;
    LensDialog dlg(parent, session, *target);
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    const img::LensCorrection lc = dlg.settings();
    previousCorrection() = dlg.preset();
    if (lc.identity()) return std::nullopt;
    const FilterFn fn = lensFilter(lc);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    // L'arrière-plan devient un calque, quel que soit le contour (PhotoCraft #30704)
    session->floatActiveBackground();
    // et change en entier, sélection ou non (PhotoCraft #30703)
    const bool ok = session->applyFilterNow(onWholeLayer(session, makeFilter(session, fn)), QObject::tr("Correction de l'objectif"));
    QApplication::restoreOverrideCursor();
    if (!ok) return std::nullopt;
    LastFilter last{QObject::tr("Correction de l'objectif"), fn};
    last.wholeLayer = true;
    last.renew = [fn](Session* s) {
        s->floatActiveBackground();
        return fn;
    };
    return last;
}
