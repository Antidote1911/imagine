#include "camerarawdialog.h"
#include "core/camerasettings.h"
#include "core/colormanage.h"

#include "curveeditor.h"
#include "camerarawview.h"
#include "startfolder.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QSaveFile>
#include <QFileInfo>
#include <QDir>
#include <QFormLayout>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QShortcut>
#include <QSlider>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QXmlStreamReader>

#include <algorithm>
#include <cmath>
#include <map>
#include <variant>

namespace {
CameraRawDialog* gCurrent = nullptr;
} // namespace

// Un curseur de réglage : libellé, glissière et champ ; un double-clic sur le libellé ou la glissière remet la valeur
// par défaut (PhotoCraft : Bind::reset)
// Rails du Mélangeur de couleurs : la teinte va d'une voisine à l'autre, la saturation et la luminance montent (PhotoCraft #9550)
static QList<QColor> mixerTrack(int tab, int band)
{
    constexpr int hues[8] = {0, 30, 60, 120, 180, 240, 270, 300};
    const auto color = [h = hues[band]](int turn, double s, double v) { return QColor::fromHsvF(float((h + turn + 360) % 360) / 360.f, float(s), float(v)); };
    if (tab == 0) return {color(-30, .9, 1), color(0, .9, 1), color(30, .9, 1)};
    if (tab == 1) return {color(0, .15, .9), color(0, 1, 1)};
    return {color(0, .9, .25), color(0, .9, .7), color(0, .3, 1)};
}

class CrSlider : public QWidget {
public:
    CrSlider(const QString& key, const QString& label, double min, double max, double step, double reset, std::function<void(double)> changed)
        : step_(step), reset_(reset), changed_(std::move(changed))
    {
        auto* l = new QVBoxLayout(this);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(0);
        auto* top = new QHBoxLayout;
        label_ = new QLabel(label);
        top->addWidget(label_, 1);
        spin_ = new QDoubleSpinBox;
        spin_->setObjectName(QStringLiteral("cr_") + key);
        spin_->setAccessibleName(label);
        const int decimals = step < 0.1 ? 2 : step < 1 ? 1 : 0;
        spin_->setDecimals(decimals);
        spin_->setRange(min, max);
        spin_->setSingleStep(step);
        spin_->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spin_->setAlignment(Qt::AlignRight);
        spin_->setFixedWidth(64);
        spin_->setValue(reset);
        top->addWidget(spin_);
        l->addLayout(top);
        slider_ = new QSlider(Qt::Horizontal);
        slider_->setRange(static_cast<int>(std::lround(min / step)), static_cast<int>(std::lround(max / step)));
        slider_->setValue(static_cast<int>(std::lround(reset / step)));
        l->addWidget(slider_);
        label_->installEventFilter(this);
        slider_->installEventFilter(this);
        connect(slider_, &QSlider::valueChanged, this, [this](int v) {
            if (busy_) return;
            busy_ = true;
            spin_->setValue(v * step_);
            busy_ = false;
            changed_(v * step_);
        });
        connect(spin_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
            if (busy_) return;
            busy_ = true;
            slider_->setValue(static_cast<int>(std::lround(v / step_)));
            busy_ = false;
            changed_(v);
        });
    }
    void setValue(double v)
    {
        busy_ = true;
        spin_->setValue(v);
        slider_->setValue(static_cast<int>(std::lround(v / step_)));
        busy_ = false;
    }
    double value() const { return spin_->value(); }
    // Le rail prend ces couleurs, de gauche à droite
    void setTrack(const QList<QColor>& colors)
    {
        QStringList stops;
        for (qsizetype i = 0; i < colors.size(); ++i) stops << QStringLiteral("stop:%1 %2").arg(double(i) / double(colors.size() - 1), 0, 'f', 2).arg(colors[i].name());
        slider_->setProperty("trackColors", QVariant::fromValue(colors));
        slider_->setStyleSheet(QStringLiteral("QSlider::groove:horizontal { height: 5px; border-radius: 2px; background: qlineargradient(x1:0, y1:0, x2:1, y2:0, %1); }"
                                              "QSlider::handle:horizontal { width: 10px; margin: -4px 0; border: 1px solid #202020; border-radius: 5px; background: #d0d0d0; }"
                                              "QSlider::handle:horizontal:hover, QSlider::handle:horizontal:focus { background: white; }")
                                   .arg(stops.join(QStringLiteral(", "))));
    }
    QDoubleSpinBox* spin() const { return spin_; }

protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        if (e->type() == QEvent::MouseButtonDblClick) {
            setValue(reset_);
            changed_(reset_);
            return true;
        }
        return QWidget::eventFilter(o, e);
    }

private:
    double step_, reset_;
    std::function<void(double)> changed_;
    QLabel* label_;
    QDoubleSpinBox* spin_;
    QSlider* slider_;
    bool busy_ = false;
};

CameraRawDialog::CameraRawDialog(QWidget* parent, Session* session) : QDialog(parent), session_(session)
{
    gCurrent = this;
    setObjectName(QStringLiteral("cameraRawDialog"));
    const img::Layer* layer = session->doc().activeLayer();
    setWindowTitle(tr("Filtre de développement RAW (%1)").arg(layer ? QString::fromStdString(layer->name) : QString()));
    auto* root = new QHBoxLayout(this);
    auto* left = new QVBoxLayout;
    auto* bottom = new QHBoxLayout;
    auto* side = new QVBoxLayout;
    view_ = new CameraRawPreview(this, session, bottom, side);
    const img::DocumentColor& color = session->doc().color;
    gamma_ = img::cameraRawGamma(color.profile ? color.profile : img::workingProfile(color.format.mode));
    view_->setGamma(gamma_);
    left->addWidget(view_, 1);
    beforeBox_ = new QCheckBox(tr("Avant"));
    beforeBox_->setObjectName(QStringLiteral("crBefore"));
    bottom->addWidget(beforeBox_);
    bottom->addStretch();
    left->addLayout(bottom);
    root->addLayout(left, 1);

    // La colonne des réglages : histogramme, menu des paramètres, sections

    auto* head = new QHBoxLayout;
    head->addWidget(new QLabel(tr("Paramètres")));
    head->addStretch();
    auto* menuButton = new QToolButton;
    menuButton->setObjectName(QStringLiteral("crSettingsMenu"));
    menuButton->setText(QStringLiteral("…"));
    menuButton->setToolTip(tr("Plus de paramètres d'image"));
    menuButton->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(menuButton);
    connect(menu->addAction(tr("Rétablir l'ouverture")), &QAction::triggered, this, [this] { resetter ? resetter(false) : resetToOpen(); });
    connect(menu->addAction(tr("Rétablir les valeurs par défaut")), &QAction::triggered, this, [this] { resetter ? resetter(true) : resetToDefault(); });
    menu->addSeparator();
    connect(menu->addAction(tr("Charger les paramètres…")), &QAction::triggered, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Charger les paramètres"), QString(), tr("Paramètres Camera Raw (*.xmp)"));
        QString error;
        if (!path.isEmpty() && !loadSettings(path, &error)) QMessageBox::warning(this, tr("Charger les paramètres"), error);
    });
    connect(menu->addAction(tr("Enregistrer les paramètres…")), &QAction::triggered, this, [this] {
        QString path = QFileDialog::getSaveFileName(this, tr("Enregistrer les paramètres"), suggestedXmp_, tr("Paramètres Camera Raw (*.xmp)"));
        if (path.isEmpty()) return;
        const QString chosen = path;
        if (!path.endsWith(QLatin1String(".xmp"), Qt::CaseInsensitive)) path += QStringLiteral(".xmp");
        if (!mayReplace(this, chosen, path)) return;
        QString error;
        if (!saveSettings(path, &error)) QMessageBox::warning(this, tr("Enregistrer les paramètres"), error);
    });
    menuButton->setMenu(menu);
    head->addWidget(menuButton);
    side->addLayout(head);

    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* column = new QWidget;
    auto* cl = new QVBoxLayout(column);
    using CR = img::CameraRaw;
    // Lumière
    {
        QVBoxLayout* s = section(cl, QStringLiteral("light"), tr("Lumière"), true);
        auto* autoButton = new QPushButton(tr("Auto"));
        autoButton->setObjectName(QStringLiteral("crAuto"));
        connect(autoButton, &QPushButton::clicked, this, [this] { autoTone(); });
        s->addWidget(autoButton, 0, Qt::AlignRight);
        addRow(s, QStringLiteral("exposure"), tr("Exposition"), -5, 5, 0.05, [](const CR& p) { return p.exposure; }, [](CR& p, float v) { p.exposure = v; });
        addRow(s, QStringLiteral("contrast"), tr("Contraste"), -100, 100, 1, [](const CR& p) { return p.contrast; }, [](CR& p, float v) { p.contrast = v; });
        addRow(s, QStringLiteral("highlights"), tr("Tons clairs"), -100, 100, 1, [](const CR& p) { return p.highlights; }, [](CR& p, float v) { p.highlights = v; });
        addRow(s, QStringLiteral("shadows"), tr("Ombres"), -100, 100, 1, [](const CR& p) { return p.shadows; }, [](CR& p, float v) { p.shadows = v; });
        addRow(s, QStringLiteral("whites"), tr("Blancs"), -100, 100, 1, [](const CR& p) { return p.whites; }, [](CR& p, float v) { p.whites = v; });
        addRow(s, QStringLiteral("blacks"), tr("Noirs"), -100, 100, 1, [](const CR& p) { return p.blacks; }, [](CR& p, float v) { p.blacks = v; });
    }
    // Couleur
    {
        QVBoxLayout* s = section(cl, QStringLiteral("color"), tr("Couleur"), false);
        addRow(s, QStringLiteral("temperature"), tr("Température"), -100, 100, 1, [](const CR& p) { return p.temperature; }, [](CR& p, float v) { p.temperature = v; });
        rows_.back().slider->setTrack({QColor(0x46, 0x82, 0xff), QColor(0xe8, 0xe8, 0xe8), QColor(0xf5, 0xc2, 0x30)});
        addRow(s, QStringLiteral("tint"), tr("Teinte", "balance des blancs"), -100, 100, 1, [](const CR& p) { return p.tint; }, [](CR& p, float v) { p.tint = v; });
        rows_.back().slider->setTrack({QColor(0x4c, 0xaf, 0x50), QColor(0xe8, 0xe8, 0xe8), QColor(0xd0, 0x40, 0xb0)});
        addRow(s, QStringLiteral("vibrance"), tr("Vibrance"), -100, 100, 1, [](const CR& p) { return p.vibrance; }, [](CR& p, float v) { p.vibrance = v; });
        addRow(s, QStringLiteral("saturation"), tr("Saturation"), -100, 100, 1, [](const CR& p) { return p.saturation; }, [](CR& p, float v) { p.saturation = v; });
    }
    // Effets : Texture, Clarté, Correction du voile ; vignetage ; grain
    {
        QVBoxLayout* s = section(cl, QStringLiteral("effects"), tr("Effets"), false);
        addRow(s, QStringLiteral("texture"), tr("Texture"), -100, 100, 1, [](const CR& p) { return p.texture; }, [](CR& p, float v) { p.texture = v; });
        addRow(s, QStringLiteral("clarity"), tr("Clarté"), -100, 100, 1, [](const CR& p) { return p.clarity; }, [](CR& p, float v) { p.clarity = v; });
        addRow(s, QStringLiteral("dehaze"), tr("Correction du voile"), -100, 100, 1, [](const CR& p) { return p.dehaze; }, [](CR& p, float v) { p.dehaze = v; });
        auto* styleRow = new QHBoxLayout;
        styleRow->addWidget(new QLabel(tr("Style")));
        vignetteStyle_ = new QComboBox;
        vignetteStyle_->setObjectName(QStringLiteral("crVignetteStyle"));
        vignetteStyle_->addItems({tr("Priorité des tons clairs"), tr("Priorité des couleurs"), tr("Recouvrement de peinture")}); // ordre de CrVignetteStyle
        styleRow->addWidget(vignetteStyle_, 1);
        s->addLayout(styleRow);
        connect(vignetteStyle_, &QComboBox::currentIndexChanged, this, [this](int i) {
            if (loading_) return;
            img::CameraRaw p = state_;
            p.vignetteStyle = static_cast<img::CrVignetteStyle>(i);
            changed(QStringLiteral("vignetteStyle"), p);
        });
        addRow(s, QStringLiteral("vignetteAmount"), tr("Vignetage"), -100, 100, 1, [](const CR& p) { return p.vignetteAmount; }, [](CR& p, float v) { p.vignetteAmount = v; });
        addRow(s, QStringLiteral("vignetteMidpoint"), tr("Milieu"), 0, 100, 1, [](const CR& p) { return p.vignetteMidpoint; }, [](CR& p, float v) { p.vignetteMidpoint = v; });
        addRow(s, QStringLiteral("vignetteRoundness"), tr("Arrondi"), -100, 100, 1, [](const CR& p) { return p.vignetteRoundness; }, [](CR& p, float v) { p.vignetteRoundness = v; });
        addRow(s, QStringLiteral("vignetteFeather"), tr("Contour progressif"), 0, 100, 1, [](const CR& p) { return p.vignetteFeather; }, [](CR& p, float v) { p.vignetteFeather = v; });
        addRow(s, QStringLiteral("vignetteHighlights"), tr("Tons clairs du vignetage"), 0, 100, 1, [](const CR& p) { return p.vignetteHighlights; },
               [](CR& p, float v) { p.vignetteHighlights = v; });
        addRow(s, QStringLiteral("grainAmount"), tr("Grain"), 0, 100, 1, [](const CR& p) { return p.grainAmount; }, [](CR& p, float v) { p.grainAmount = v; });
        addRow(s, QStringLiteral("grainSize"), tr("Taille du grain"), 0, 100, 1, [](const CR& p) { return p.grainSize; }, [](CR& p, float v) { p.grainSize = v; });
        addRow(s, QStringLiteral("grainRoughness"), tr("Rugosité du grain"), 0, 100, 1, [](const CR& p) { return p.grainRoughness; }, [](CR& p, float v) { p.grainRoughness = v; });
    }
    // Courbe : la courbe par points, puis la courbe paramétrique et ses séparations
    {
        QVBoxLayout* s = section(cl, QStringLiteral("curve"), tr("Courbe"), false);
        curve_ = new CurveEditor([this] {
            if (loading_) return;
            img::CameraRaw p = state_;
            p.pointCurve.clear();
            const img::CurvePoints& pts = curve_->points();
            const bool identity = pts.size() == 2 && pts[0] == std::pair{0.0f, 0.0f} && pts[1] == std::pair{1.0f, 1.0f};
            if (!identity)
                for (const auto& [x, y] : pts) p.pointCurve.push_back({std::round(x * 255), std::round(y * 255)});
            changed(QStringLiteral("pointCurve"), p);
        });
        curve_->setObjectName(QStringLiteral("crCurve"));
        s->addWidget(curve_, 0, Qt::AlignHCenter);
        addRow(s, QStringLiteral("curveHighlights"), tr("Tons clairs"), -100, 100, 1, [](const CR& p) { return p.curveHighlights; }, [](CR& p, float v) { p.curveHighlights = v; });
        addRow(s, QStringLiteral("curveLights"), tr("Tons moyens clairs"), -100, 100, 1, [](const CR& p) { return p.curveLights; }, [](CR& p, float v) { p.curveLights = v; });
        addRow(s, QStringLiteral("curveDarks"), tr("Tons moyens foncés"), -100, 100, 1, [](const CR& p) { return p.curveDarks; }, [](CR& p, float v) { p.curveDarks = v; });
        addRow(s, QStringLiteral("curveShadows"), tr("Tons foncés"), -100, 100, 1, [](const CR& p) { return p.curveShadows; }, [](CR& p, float v) { p.curveShadows = v; });
        const QString splits[3] = {tr("Séparation des ombres"), tr("Séparation des tons moyens"), tr("Séparation des tons clairs")};
        const QString splitKeys[3] = {QStringLiteral("curveShadowSplit"), QStringLiteral("curveMidtoneSplit"), QStringLiteral("curveHighlightSplit")};
        for (int i = 0; i < 3; ++i)
            addRow(s, splitKeys[i], splits[i], 0, 100, 1, [i](const CR& p) { return p.curveSplits[i]; }, [i](CR& p, float v) { p.curveSplits[i] = v; });
    }
    // Mélangeur de couleurs : Teinte, Saturation, Luminance sur huit plages
    {
        QVBoxLayout* s = section(cl, QStringLiteral("colorMixer"), tr("Mélangeur de couleurs"), false);
        auto* tabs = new QHBoxLayout;
        auto* group = new QButtonGroup(this);
        mixer_ = new QStackedWidget;
        const QString tabNames[3] = {tr("Teinte"), tr("Saturation"), tr("Luminance")};
        const QString tabKeys[3] = {QStringLiteral("hslHue"), QStringLiteral("hslSat"), QStringLiteral("hslLum")};
        const QString bands[8] = {tr("Rouges"), tr("Orangés"), tr("Jaunes"), tr("Verts"), tr("Bleu-vert"), tr("Bleus"), tr("Violets"), tr("Magentas")};
        for (int t = 0; t < 3; ++t) {
            auto* b = new QToolButton;
            b->setText(tabNames[t]);
            b->setObjectName(QStringLiteral("crMixerTab%1").arg(t));
            b->setCheckable(true);
            b->setChecked(t == 0);
            group->addButton(b, t);
            tabs->addWidget(b);
            auto* page = new QWidget;
            auto* pl = new QVBoxLayout(page);
            pl->setContentsMargins(0, 0, 0, 0);
            for (int k = 0; k < 8; ++k) {
                const auto get = [t, k](const CR& p) { return t == 0 ? p.hslHue[k] : t == 1 ? p.hslSat[k] : p.hslLum[k]; };
                const auto set = [t, k](CR& p, float v) { (t == 0 ? p.hslHue : t == 1 ? p.hslSat : p.hslLum)[k] = v; };
                addRow(pl, tabKeys[t] + QString::number(k), bands[k], -100, 100, 1, get, set);
                rows_.back().slider->setTrack(mixerTrack(t, k));
            }
            mixer_->addWidget(page);
        }
        connect(group, &QButtonGroup::idClicked, mixer_, &QStackedWidget::setCurrentIndex);
        s->addLayout(tabs);
        s->addWidget(mixer_);
    }
    // Étalonnage des couleurs : quatre roues (Teinte, Saturation, Luminance), Fusion et Équilibre
    {
        QVBoxLayout* s = section(cl, QStringLiteral("colorGrading"), tr("Étalonnage des couleurs"), false);
        const QString wheels[4] = {tr("Ombres"), tr("Tons moyens"), tr("Tons clairs"), tr("Global")};
        const QString keys[4] = {QStringLiteral("gradeShadows"), QStringLiteral("gradeMidtones"), QStringLiteral("gradeHighlights"), QStringLiteral("gradeGlobal")};
        for (int w = 0; w < 4; ++w) {
            auto* caption = new QLabel(wheels[w]);
            QFont f = caption->font();
            f.setBold(true);
            caption->setFont(f);
            s->addWidget(caption);
            const auto wheel = [w](CR& p) -> img::CrWheel& { return w == 0 ? p.gradeShadows : w == 1 ? p.gradeMidtones : w == 2 ? p.gradeHighlights : p.gradeGlobal; };
            const auto cwheel = [w](const CR& p) -> const img::CrWheel& { return w == 0 ? p.gradeShadows : w == 1 ? p.gradeMidtones : w == 2 ? p.gradeHighlights : p.gradeGlobal; };
            addRow(s, keys[w] + QStringLiteral("Hue"), tr("Teinte"), 0, 360, 1, [cwheel](const CR& p) { return cwheel(p).hue; }, [wheel](CR& p, float v) { wheel(p).hue = v; });
            addRow(s, keys[w] + QStringLiteral("Sat"), tr("Saturation"), 0, 100, 1, [cwheel](const CR& p) { return cwheel(p).sat; }, [wheel](CR& p, float v) { wheel(p).sat = v; });
            addRow(s, keys[w] + QStringLiteral("Lum"), tr("Luminance"), -100, 100, 1, [cwheel](const CR& p) { return cwheel(p).lum; }, [wheel](CR& p, float v) { wheel(p).lum = v; });
        }
        addRow(s, QStringLiteral("gradeBlending"), tr("Fusion"), 0, 100, 1, [](const CR& p) { return p.gradeBlending; }, [](CR& p, float v) { p.gradeBlending = v; });
        addRow(s, QStringLiteral("gradeBalance"), tr("Équilibre"), -100, 100, 1, [](const CR& p) { return p.gradeBalance; }, [](CR& p, float v) { p.gradeBalance = v; });
    }
    // Détails : netteté et réduction du bruit
    {
        QVBoxLayout* s = section(cl, QStringLiteral("detail"), tr("Détails"), false);
        addRow(s, QStringLiteral("sharpenAmount"), tr("Netteté"), 0, 150, 1, [](const CR& p) { return p.sharpenAmount; }, [](CR& p, float v) { p.sharpenAmount = v; });
        addRow(s, QStringLiteral("sharpenRadius"), tr("Rayon"), 0.5, 3, 0.1, [](const CR& p) { return p.sharpenRadius; }, [](CR& p, float v) { p.sharpenRadius = v; });
        addRow(s, QStringLiteral("sharpenDetail"), tr("Détail"), 0, 100, 1, [](const CR& p) { return p.sharpenDetail; }, [](CR& p, float v) { p.sharpenDetail = v; });
        addRow(s, QStringLiteral("sharpenMasking"), tr("Masquage"), 0, 100, 1, [](const CR& p) { return p.sharpenMasking; }, [](CR& p, float v) { p.sharpenMasking = v; });
        addRow(s, QStringLiteral("noiseLuminance"), tr("Réduction du bruit"), 0, 100, 1, [](const CR& p) { return p.noiseLuminance; }, [](CR& p, float v) { p.noiseLuminance = v; });
        addRow(s, QStringLiteral("noiseLuminanceDetail"), tr("Détail de luminance"), 0, 100, 1, [](const CR& p) { return p.noiseLuminanceDetail; },
               [](CR& p, float v) { p.noiseLuminanceDetail = v; });
        addRow(s, QStringLiteral("noiseColor"), tr("Réduction du bruit de couleur"), 0, 100, 1, [](const CR& p) { return p.noiseColor; }, [](CR& p, float v) { p.noiseColor = v; });
        addRow(s, QStringLiteral("noiseColorDetail"), tr("Détail des couleurs"), 0, 100, 1, [](const CR& p) { return p.noiseColorDetail; }, [](CR& p, float v) { p.noiseColorDetail = v; });
    }
    // Étalonnage : teinte des ombres, puis teinte et saturation de chaque couleur primaire
    {
        QVBoxLayout* s = section(cl, QStringLiteral("calibration"), tr("Étalonnage"), false);
        addRow(s, QStringLiteral("shadowTint"), tr("Teinte des ombres"), -100, 100, 1, [](const CR& p) { return p.shadowTint; }, [](CR& p, float v) { p.shadowTint = v; });
        const QString primaries[3] = {tr("rouge"), tr("vert"), tr("bleu")};
        for (int i = 0; i < 3; ++i) {
            addRow(s, QStringLiteral("calibrationHue%1").arg(i), tr("Teinte primaire %1").arg(primaries[i]), -100, 100, 1, [i](const CR& p) { return p.calibrationHue[i]; },
                   [i](CR& p, float v) { p.calibrationHue[i] = v; });
            addRow(s, QStringLiteral("calibrationSat%1").arg(i), tr("Saturation primaire %1").arg(primaries[i]), -100, 100, 1, [i](const CR& p) { return p.calibrationSat[i]; },
                   [i](CR& p, float v) { p.calibrationSat[i] = v; });
        }
    }
    column->setObjectName("crColumn");
    cl->addStretch();
    // Tous les réglages en texte, en dernier : les actions et les filtres dynamiques le retiennent et le reposent
    encoded_ = new QLineEdit;
    encoded_->setObjectName(QStringLiteral("crSettings"));
    encoded_->setVisible(false);
    cl->addWidget(encoded_);
    connect(encoded_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (loading_) return;
        setSettings(decode(text));
    });
    scroll->setWidget(column);
    side->addWidget(scroll, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("OK"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    side->addWidget(buttons);
    auto* sideWidget = new QWidget;
    sideWidget->setLayout(side);
    sideWidget->setFixedWidth(340);
    root->addWidget(sideWidget);

    connect(beforeBox_, &QCheckBox::toggled, this, [this] { develop(); });
    auto* undoKey = new QShortcut(QKeySequence::Undo, this);
    connect(undoKey, &QShortcut::activated, this, [this] { undo(); });
    auto* redoKey = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+Z")), this);
    connect(redoKey, &QShortcut::activated, this, [this] { redo(); });

    history_ = {{state_, crop_}};
    syncWidgets();
    resize(1200, 800);
    develop();
}

CameraRawDialog::~CameraRawDialog()
{
    if (gCurrent == this) gCurrent = nullptr;
}

QVBoxLayout* CameraRawDialog::section(QVBoxLayout* column, const QString& key, const QString& title, bool open)
{
    // Une section repliable, son état retenu (PhotoCraft : craft_imaging.raw_develop.section.<nom>)
    QSettings settings;
    const QString saveKey = QStringLiteral("cameraRaw/section/") + key;
    open = settings.value(saveKey, open).toBool();
    auto* head = new QToolButton;
    head->setObjectName(QStringLiteral("crSection_") + key);
    head->setText(title);
    head->setCheckable(true);
    head->setChecked(open);
    head->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    head->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
    head->setAutoRaise(true);
    QFont f = head->font();
    f.setBold(true);
    head->setFont(f);
    column->addWidget(head);
    auto* body = new QWidget;
    body->setVisible(open);
    auto* l = new QVBoxLayout(body);
    l->setContentsMargins(8, 0, 0, 6);
    column->addWidget(body);
    connect(head, &QToolButton::toggled, body, [head, body, saveKey](bool on) {
        body->setVisible(on);
        head->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
        QSettings().setValue(saveKey, on);
    });
    return l;
}

void CameraRawDialog::addRow(QVBoxLayout* into, const QString& key, const QString& label, double min, double max, double step,
                             std::function<float(const img::CameraRaw&)> get, std::function<void(img::CameraRaw&, float)> set)
{
    const img::CameraRaw defaults;
    auto* slider = new CrSlider(key, label, min, max, step, get(defaults), [this, key, set](double v) {
        if (loading_) return;
        img::CameraRaw p = state_;
        set(p, static_cast<float>(v));
        changed(key, p);
    });
    const int diagnostic = key == "blacks" || key == "shadows" ? -1 : key == "exposure" || key == "highlights" || key == "whites" ? 1 : 0;
    if (diagnostic) {
        auto* bar = slider->findChild<QSlider*>();
        connect(bar, &QSlider::sliderPressed, this, [this, diagnostic] {
            if (QApplication::keyboardModifiers().testFlag(Qt::AltModifier)) view_->diagnostic(diagnostic);
        });
        connect(bar, &QSlider::sliderReleased, this, [this] { view_->diagnostic(0); });
    }
    into->addWidget(slider);
    rows_.push_back({std::move(get), std::move(set), slider});
}

void CameraRawDialog::changed(const QString& key, const img::CameraRaw& s)
{
    if (s == state_) return;
    state_ = s;
    // Les pas d'un même réglage qui se suivent font un seul état d'historique
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (key == lastKey_ && now - lastAt_ < 800 && historyAt_ > 0 && historyAt_ + 1 == history_.size()) {
        history_.back() = {state_, crop_};
    } else {
        history_.resize(historyAt_ + 1);
        history_.push_back({state_, crop_});
        historyAt_ = history_.size() - 1;
    }
    lastKey_ = key;
    lastAt_ = now;
    loading_ = true;
    encoded_->setText(encode(state_));
    loading_ = false;
    schedule();
}

void CameraRawDialog::opening(const QString& path, const img::CameraRaw& initial, img::RawCrop crop, bool edit)
{
    const QFileInfo file(path);
    setWindowTitle(tr("Camera Raw (%1)").arg(file.fileName()));
    if (!edit) findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->setText(tr("Ouvrir"));
    suggestedXmp_ = file.completeBaseName() + ".xmp";
    if (!edit) {
        suggestedXmp_ = file.absoluteDir().filePath(suggestedXmp_);
        if (!QFileInfo::exists(suggestedXmp_) && QFileInfo::exists(suggestedXmp_.chopped(3) + "XMP"))
            suggestedXmp_ = suggestedXmp_.chopped(3) + "XMP";
    }
    crop_ = initialCrop_ = crop;
    auto* column = static_cast<QVBoxLayout*>(findChild<QWidget*>("crColumn")->layout());
    auto* body = section(column, "crop", tr("Recadrage"), crop_ != img::RawCrop{});
    for (int i = 0; i < column->count(); ++i)
        if (column->itemAt(i)->spacerItem()) { column->addItem(column->takeAt(i)); break; }
    auto* form = new QFormLayout;
    body->addLayout(form);
    const QStringList labels{tr("Gauche"), tr("Haut"), tr("Droite"), tr("Bas"), tr("Angle")};
    const char* names[] = {"Left", "Top", "Right", "Bottom", "Angle"};
    for (int i = 0; i < 5; ++i) {
        auto* spin = framing_[i] = new QDoubleSpinBox;
        spin->setObjectName(QStringLiteral("crCrop") + names[i]);
        spin->setRange(i == 4 ? -45 : 0, i == 4 ? 45 : 100);
        spin->setDecimals(3);
        spin->setSingleStep(i == 4 ? .1 : 1);
        spin->setSuffix(i == 4 ? QStringLiteral("°") : QStringLiteral(" %"));
        spin->setKeyboardTracking(false);
        form->addRow(labels[i], spin);
        connect(spin, &QDoubleSpinBox::valueChanged, this, [this, i](double value) {
            if (loading_) return;
            auto next = crop_;
            double* fields[] = {&next.left, &next.top, &next.right, &next.bottom, &next.angle};
            *fields[i] = i == 4 ? value : value * .01;
            if (next.valid()) {
                crop_ = next;
                setSettings(state_);
            } else syncWidgets();
        });
    }
    auto* clear = new QPushButton(tr("Réinitialiser le cadrage"));
    clear->setAutoDefault(false);
    body->addWidget(clear);
    connect(clear, &QPushButton::clicked, this, [this] { crop_ = {}; setSettings(state_); });
    open_ = state_ = initial;
    history_ = {{state_, crop_}};
    historyAt_ = 0;
    gamma_ = 0;
    view_->setGamma(1.8f);
    syncWidgets();
    develop();
}

void CameraRawDialog::setSettings(const img::CameraRaw& s, bool record)
{
    state_ = s;
    state_.encodingGamma = 0; // celle du document ouvert, ajoutée par settings()
    if (record) {
        history_.resize(historyAt_ + 1);
        history_.push_back({state_, crop_});
        historyAt_ = history_.size() - 1;
    } else {
        // À la réouverture d’un filtre dynamique, Rétablir et Annuler partent de ses réglages enregistrés.
        open_ = state_;
        history_ = {{state_, crop_}};
        historyAt_ = 0;
    }
    lastKey_.clear();
    syncWidgets();
    schedule();
}

void CameraRawDialog::setRecipe(const img::CameraRaw& s, const img::RawCrop& crop)
{
    crop_ = crop;
    setSettings(s);
}

void CameraRawDialog::syncWidgets()
{
    loading_ = true;
    if (framing_[0]) {
        const double values[] = {100 * crop_.left, 100 * crop_.top, 100 * crop_.right, 100 * crop_.bottom, crop_.angle};
        for (int i = 0; i < 5; ++i) framing_[i]->setValue(values[i]);
        view_->update();
    }
    for (const Row& r : rows_) r.slider->setValue(r.get(state_));
    vignetteStyle_->setCurrentIndex(static_cast<int>(state_.vignetteStyle));
    img::CurvePoints pts;
    for (const auto& q : state_.pointCurve) pts.emplace_back(q[0] / 255.0f, q[1] / 255.0f);
    curve_->setPoints(pts);
    encoded_->setText(encode(state_));
    loading_ = false;
}

bool CameraRawDialog::undo()
{
    if (historyAt_ == 0) return false;
    state_ = history_[--historyAt_].settings;
    crop_ = history_[historyAt_].crop;
    lastKey_.clear();
    syncWidgets();
    schedule();
    return true;
}

bool CameraRawDialog::redo()
{
    if (historyAt_ + 1 >= history_.size()) return false;
    state_ = history_[++historyAt_].settings;
    crop_ = history_[historyAt_].crop;
    lastKey_.clear();
    syncWidgets();
    schedule();
    return true;
}

void CameraRawDialog::resetToOpen() { crop_ = initialCrop_; setSettings(open_); }
void CameraRawDialog::resetToDefault() { crop_ = {}; setSettings(img::CameraRaw{}); }
void CameraRawDialog::setBefore(bool on) { beforeBox_->setChecked(on); }

void CameraRawDialog::autoTone()
{
    // Auto d'après l'image d'avant (PhotoCraft : auto_tone sur les pixels du document)
    img::CameraRaw p = state_;
    img::cameraRawAutoTone(view_->original(), p);
    setSettings(p);
}

void CameraRawDialog::schedule()
{
    if (pending_) return;
    pending_ = true;
    QTimer::singleShot(0, this, [this] {
        pending_ = false;
        develop();
        if (edited) edited();
    });
}

const QImage& CameraRawDialog::image() const { return view_->image(); }

void CameraRawDialog::develop()
{
    view_->develop(state_, beforeBox_->isChecked());
}

FilterFn CameraRawDialog::filter() const { return cameraRawFilter(settings()); }

img::CameraRaw CameraRawDialog::settings() const
{
    img::CameraRaw p = state_;
    p.encodingGamma = gamma_;
    return p;
}

bool CameraRawDialog::loadSettings(const QString& path, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = tr("Impossible de lire %1").arg(path);
        return false;
    }
    QStringList ignored;
    img::RawCrop crop;
    const auto p = loadCameraRawXmp(f.read(4 * 1024 * 1024 + 1), state_, &ignored, error, framing_[0] ? &crop : nullptr);
    if (!p) return false;
    if (framing_[0] && !ignored.contains("Crop")) crop_ = crop;
    setSettings(*p);
    return true;
}

bool CameraRawDialog::saveSettings(const QString& path, QString* error) const
{
    QSaveFile f(path);
    const auto bytes = saveCameraRawXmp(state_, crop_);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
        if (error) *error = tr("Impossible d'écrire %1").arg(path);
        return false;
    }
    return true;
}

QString CameraRawDialog::encode(const img::CameraRaw& s) { return QString::fromStdString(img::crEncode(s)); }

img::CameraRaw CameraRawDialog::decode(const QString& text) { return img::crDecode(text.toStdString()).value_or(img::CameraRaw{}); }

// Camera Raw .xmp (PhotoCraft crates/io/src/camera_raw_xmp.rs) : l'espace crs: sur un rdf:Description, en attributs ou
// en éléments
namespace {
const QString kCrsNs = QStringLiteral("http://ns.adobe.com/camera-raw-settings/1.0/");

struct XmpScalar {
    const char* name;
    float* (*field)(img::CameraRaw&);
    float lo, hi;
};
#define CRF(expr) [](img::CameraRaw& p) -> float* { return &p.expr; }
const XmpScalar kScalars[] = {
    {"IncrementalTemperature", CRF(temperature), -100, 100}, {"IncrementalTint", CRF(tint), -100, 100},
    {"Exposure2012", CRF(exposure), -5, 5}, {"Contrast2012", CRF(contrast), -100, 100}, {"Highlights2012", CRF(highlights), -100, 100},
    {"Shadows2012", CRF(shadows), -100, 100}, {"Whites2012", CRF(whites), -100, 100}, {"Blacks2012", CRF(blacks), -100, 100},
    {"Texture", CRF(texture), -100, 100}, {"Clarity2012", CRF(clarity), -100, 100}, {"Dehaze", CRF(dehaze), -100, 100},
    {"Vibrance", CRF(vibrance), -100, 100}, {"Saturation", CRF(saturation), -100, 100},
    {"ParametricShadows", CRF(curveShadows), -100, 100}, {"ParametricDarks", CRF(curveDarks), -100, 100},
    {"ParametricLights", CRF(curveLights), -100, 100}, {"ParametricHighlights", CRF(curveHighlights), -100, 100},
    {"ParametricShadowSplit", CRF(curveSplits[0]), 0, 100}, {"ParametricMidtoneSplit", CRF(curveSplits[1]), 0, 100},
    {"ParametricHighlightSplit", CRF(curveSplits[2]), 0, 100},
    {"HueAdjustmentRed", CRF(hslHue[0]), -100, 100}, {"HueAdjustmentOrange", CRF(hslHue[1]), -100, 100},
    {"HueAdjustmentYellow", CRF(hslHue[2]), -100, 100}, {"HueAdjustmentGreen", CRF(hslHue[3]), -100, 100},
    {"HueAdjustmentAqua", CRF(hslHue[4]), -100, 100}, {"HueAdjustmentBlue", CRF(hslHue[5]), -100, 100},
    {"HueAdjustmentPurple", CRF(hslHue[6]), -100, 100}, {"HueAdjustmentMagenta", CRF(hslHue[7]), -100, 100},
    {"SaturationAdjustmentRed", CRF(hslSat[0]), -100, 100}, {"SaturationAdjustmentOrange", CRF(hslSat[1]), -100, 100},
    {"SaturationAdjustmentYellow", CRF(hslSat[2]), -100, 100}, {"SaturationAdjustmentGreen", CRF(hslSat[3]), -100, 100},
    {"SaturationAdjustmentAqua", CRF(hslSat[4]), -100, 100}, {"SaturationAdjustmentBlue", CRF(hslSat[5]), -100, 100},
    {"SaturationAdjustmentPurple", CRF(hslSat[6]), -100, 100}, {"SaturationAdjustmentMagenta", CRF(hslSat[7]), -100, 100},
    {"LuminanceAdjustmentRed", CRF(hslLum[0]), -100, 100}, {"LuminanceAdjustmentOrange", CRF(hslLum[1]), -100, 100},
    {"LuminanceAdjustmentYellow", CRF(hslLum[2]), -100, 100}, {"LuminanceAdjustmentGreen", CRF(hslLum[3]), -100, 100},
    {"LuminanceAdjustmentAqua", CRF(hslLum[4]), -100, 100}, {"LuminanceAdjustmentBlue", CRF(hslLum[5]), -100, 100},
    {"LuminanceAdjustmentPurple", CRF(hslLum[6]), -100, 100}, {"LuminanceAdjustmentMagenta", CRF(hslLum[7]), -100, 100},
    {"SplitToningShadowHue", CRF(gradeShadows.hue), 0, 360}, {"SplitToningShadowSaturation", CRF(gradeShadows.sat), 0, 100},
    {"ColorGradeShadowLum", CRF(gradeShadows.lum), -100, 100}, {"ColorGradeMidtoneHue", CRF(gradeMidtones.hue), 0, 360},
    {"ColorGradeMidtoneSat", CRF(gradeMidtones.sat), 0, 100}, {"ColorGradeMidtoneLum", CRF(gradeMidtones.lum), -100, 100},
    {"SplitToningHighlightHue", CRF(gradeHighlights.hue), 0, 360}, {"SplitToningHighlightSaturation", CRF(gradeHighlights.sat), 0, 100},
    {"ColorGradeHighlightLum", CRF(gradeHighlights.lum), -100, 100}, {"ColorGradeGlobalHue", CRF(gradeGlobal.hue), 0, 360},
    {"ColorGradeGlobalSat", CRF(gradeGlobal.sat), 0, 100}, {"ColorGradeGlobalLum", CRF(gradeGlobal.lum), -100, 100},
    {"ColorGradeBlending", CRF(gradeBlending), 0, 100}, {"SplitToningBalance", CRF(gradeBalance), -100, 100},
    {"Sharpness", CRF(sharpenAmount), 0, 150}, {"SharpenRadius", CRF(sharpenRadius), 0.5f, 3}, {"SharpenDetail", CRF(sharpenDetail), 0, 100},
    {"SharpenEdgeMasking", CRF(sharpenMasking), 0, 100}, {"LuminanceSmoothing", CRF(noiseLuminance), 0, 100},
    {"LuminanceNoiseReductionDetail", CRF(noiseLuminanceDetail), 0, 100}, {"ColorNoiseReduction", CRF(noiseColor), 0, 100},
    {"ColorNoiseReductionDetail", CRF(noiseColorDetail), 0, 100}, {"GrainAmount", CRF(grainAmount), 0, 100},
    {"GrainSize", CRF(grainSize), 0, 100}, {"GrainFrequency", CRF(grainRoughness), 0, 100},
    {"PostCropVignetteAmount", CRF(vignetteAmount), -100, 100}, {"PostCropVignetteMidpoint", CRF(vignetteMidpoint), 0, 100},
    {"PostCropVignetteRoundness", CRF(vignetteRoundness), -100, 100}, {"PostCropVignetteFeather", CRF(vignetteFeather), 0, 100},
    {"PostCropVignetteHighlightContrast", CRF(vignetteHighlights), 0, 100},
    {"ShadowTint", CRF(shadowTint), -100, 100}, {"RedHue", CRF(calibrationHue[0]), -100, 100}, {"RedSaturation", CRF(calibrationSat[0]), -100, 100},
    {"GreenHue", CRF(calibrationHue[1]), -100, 100}, {"GreenSaturation", CRF(calibrationSat[1]), -100, 100},
    {"BlueHue", CRF(calibrationHue[2]), -100, 100}, {"BlueSaturation", CRF(calibrationSat[2]), -100, 100},
};
#undef CRF
const std::pair<const char*, std::vector<std::array<float, 2>> img::CameraRaw::*> kCurves[] = {
    {"ToneCurvePV2012", &img::CameraRaw::pointCurve},
    {"ToneCurvePV2012Red", &img::CameraRaw::pointCurveRed},
    {"ToneCurvePV2012Green", &img::CameraRaw::pointCurveGreen},
    {"ToneCurvePV2012Blue", &img::CameraRaw::pointCurveBlue},
};
const char* const kMetadata[] = {"Version", "ProcessVersion", "HasSettings", "WhiteBalance", "ToneCurveName2012", "CameraProfile", "PresetType", "UUID",
                                 "SupportsAmount", "SupportsColor", "SupportsMonochrome", "SupportsHighDynamicRange", "SupportsNormalDynamicRange",
                                 "SupportsSceneReferred", "SupportsOutputReferred", "CameraModelRestriction", "Copyright", "ContactInfo", "Name",
                                 "ShortName", "SortName", "Group", "Description", "RawFileName"};
const char* const kCropKeys[] = {"HasCrop", "CropTop", "CropLeft", "CropBottom", "CropRight", "CropAngle"};

std::optional<float> crNumber(QString s)
{
    s = s.trimmed();
    if (s.startsWith(QLatin1Char('+'))) s.remove(0, 1);
    bool ok = false;
    const float v = s.toFloat(&ok);
    if (!ok || !std::isfinite(v)) return std::nullopt;
    return v;
}

QString crSigned(float v, int decimals)
{
    QString s = QString::number(static_cast<double>(v), 'f', decimals);
    if (v > 0 && !s.startsWith(QLatin1Char('+'))) s.prepend(QLatin1Char('+'));
    return s;
}

// Un réglage sans équivalent, à sa valeur neutre, ne change rien : il n'est pas signalé
bool neutralSetting(const QString& name, const QString& value)
{
    const QString v = value.trimmed();
    // Neutres à cette seule valeur : 0 y change l'image (PhotoCraft #28641, #28623)
    if (name == QLatin1String("ColorNoiseReductionSmoothness")) return crNumber(v) == 50.0f;
    if (name == QLatin1String("CurveRefineSaturation")) return crNumber(v) == 100.0f;
    if (v.compare(QLatin1String("false"), Qt::CaseInsensitive) == 0 || crNumber(v) == 0.0f) return true;
    if (name == QLatin1String("GrainSeed")) return true;
    if (name == QLatin1String("VignetteMidpoint")) return crNumber(v) == 50.0f;
    if (name == QLatin1String("PerspectiveScale")) return crNumber(v) == 100.0f;
    return name.startsWith(QLatin1String("Defringe")) && name.contains(QLatin1String("Hue"));
}
} // namespace

std::optional<img::CameraRaw> loadCameraRawXmp(const QByteArray& bytes, const img::CameraRaw& base, QStringList* ignored, QString* error, img::RawCrop* crop, int* applied)
{
    const auto fail = [&](const QString& why) -> std::optional<img::CameraRaw> {
        if (error) *error = why;
        return std::nullopt;
    };
    if (bytes.size() > 4 * 1024 * 1024) return fail(QObject::tr("Le fichier de paramètres est trop gros"));
    // Les réglages crs: par nom : texte, ou éléments d'un rdf:Seq
    std::map<QString, std::variant<QString, QStringList, std::monostate>> entries;
    QXmlStreamReader xml(bytes);
    int depth = 0, descriptionDepth = -1;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            ++depth;
            if (depth > 256) return fail(QObject::tr("Ce n'est pas un fichier de paramètres Camera Raw (imbrication trop profonde)"));
            if (xml.namespaceUri() == QLatin1String("http://www.w3.org/1999/02/22-rdf-syntax-ns#") && xml.name() == QLatin1String("Description")) {
                descriptionDepth = depth;
                for (const QXmlStreamAttribute& a : xml.attributes())
                    if (a.namespaceUri() == kCrsNs) entries[a.name().toString()] = a.value().toString();
                continue;
            }
            if (descriptionDepth >= 0 && depth == descriptionDepth + 1 && xml.namespaceUri() == kCrsNs) {
                const QString name = xml.name().toString();
                // Texte, ou une suite rdf:Seq / rdf:Bag d'éléments rdf:li textuels ; autre chose : une structure
                QStringList items;
                QString text;
                bool seq = false, structured = false;
                int inner = 0;
                while (!xml.atEnd()) {
                    xml.readNext();
                    if (xml.isStartElement()) {
                        ++inner;
                        if (inner == 1 && (xml.name() == QLatin1String("Seq") || xml.name() == QLatin1String("Bag") || xml.name() == QLatin1String("Alt"))) seq = true;
                        else if (inner == 2 && seq && xml.name() == QLatin1String("li")) items << xml.readElementText(QXmlStreamReader::IncludeChildElements), --inner;
                        else structured = true;
                    } else if (xml.isEndElement()) {
                        if (inner == 0) break;
                        --inner;
                    } else if (xml.isCharacters() && inner == 0) {
                        text += xml.text();
                    }
                }
                --depth;
                if (structured) entries[name] = std::monostate{};
                else if (seq) entries[name] = items;
                else entries[name] = text.trimmed();
            }
        } else if (xml.isEndElement()) {
            if (depth == descriptionDepth) descriptionDepth = -1;
            --depth;
        }
    }
    if (xml.hasError()) return fail(QObject::tr("Ce n'est pas un fichier de paramètres Camera Raw (%1)").arg(xml.errorString()));
    if (entries.empty()) return fail(QObject::tr("Aucun paramètre Camera Raw dans le fichier"));
    img::CameraRaw next = base;
    QStringList skipped;
    int count = 0;
    for (const auto& [name, value] : entries) {
        const std::string key = name.toStdString();
        const auto curve = std::find_if(std::begin(kCurves), std::end(kCurves), [&](const auto& c) { return key == c.first; });
        if (curve != std::end(kCurves)) {
            const QStringList* items = std::get_if<QStringList>(&value);
            std::vector<std::array<float, 2>> pts;
            bool ok = items != nullptr;
            if (items)
                for (const QString& item : *items) {
                    const qsizetype comma = item.indexOf(QLatin1Char(','));
                    const auto x = comma < 0 ? std::nullopt : crNumber(item.left(comma)), y = comma < 0 ? std::nullopt : crNumber(item.mid(comma + 1));
                    if (!x || !y) ok = false;
                    else pts.push_back({*x, *y});
                }
            if (!ok || !img::crValidateCurve(pts).empty()) {
                skipped << name;
                continue;
            }
            // La courbe linéaire de Camera Raw (ses deux extrémités) est la courbe vide
            if (pts == std::vector<std::array<float, 2>>{{0, 0}, {255, 255}}) pts.clear();
            next.*(curve->second) = pts;
            ++count;
            continue;
        }
        const QString* text = std::get_if<QString>(&value);
        const bool metadata = std::any_of(std::begin(kMetadata), std::end(kMetadata), [&](const char* m) { return key == m; });
        if (!text) {
            if (!metadata) skipped << name;
            continue;
        }
        if (std::any_of(std::begin(kCropKeys), std::end(kCropKeys), [&](const char* m) { return key == m; })) continue; // pas de recadrage dans le filtre
        const auto scalar = std::find_if(std::begin(kScalars), std::end(kScalars), [&](const XmpScalar& s) { return key == s.name; });
        if (scalar != std::end(kScalars)) {
            if (const auto v = crNumber(*text)) *scalar->field(next) = std::clamp(*v, scalar->lo, scalar->hi), ++count;
            else skipped << name;
        } else if (name == QLatin1String("PostCropVignetteStyle")) {
            const QString t = text->trimmed();
            count += t == QLatin1String("1") || t == QLatin1String("2") || t == QLatin1String("3");
            if (t == QLatin1String("1")) next.vignetteStyle = img::CrVignetteStyle::HighlightPriority;
            else if (t == QLatin1String("2")) next.vignetteStyle = img::CrVignetteStyle::ColorPriority;
            else if (t == QLatin1String("3")) next.vignetteStyle = img::CrVignetteStyle::PaintOverlay;
            else skipped << name;
        } else if (!metadata && !neutralSetting(name, *text)) {
            skipped << name;
        }
    }
    // Sans fusion dans le fichier : une ancienne teinte partielle seule mêle tout (100), l'étalonnage a sa valeur ordinaire
    // (PhotoCraft #28951)
    const auto holds = [&](const char* prefix) { return std::ranges::any_of(entries, [&](const auto& e) { return e.first.startsWith(QLatin1String(prefix)); }); };
    if (!holds("ColorGradeBlending")) {
        if (holds("ColorGrade")) next.gradeBlending = 50;
        else if (holds("SplitToning")) next.gradeBlending = 100;
    }
    // Les réglages d'un effet éteint ne changent rien, quel que soit leur nombre : ceux de Glow quand Glow est nul ou absent, le
    // lissage du bruit de couleur quand sa réduction est nulle. Une valeur illisible reste signalée (PhotoCraft #28641)
    const auto numberOf = [&](const QString& name) {
        const auto it = entries.find(name);
        const auto* text = it == entries.end() ? nullptr : std::get_if<QString>(&it->second);
        return text ? crNumber(*text) : std::nullopt;
    };
    const bool glowOff = !entries.contains(QStringLiteral("Glow")) || numberOf(QStringLiteral("Glow")) == 0.0f;
    static const QStringList kGlowParts{"GlowRange", "GlowSpread", "GlowWarmth", "GlowStyle", "GlowDirection", "GlowSoftness"};
    skipped.removeIf([&](const QString& name) {
        return numberOf(name) && (name == QLatin1String("ColorNoiseReductionSmoothness") ? next.noiseColor == 0 : glowOff && kGlowParts.contains(name));
    });
    if (crop) {
        *crop = {};
        const auto textOf = [&](const char* key) {
            const auto it = entries.find(QLatin1String(key));
            const auto* v = it == entries.end() ? nullptr : std::get_if<QString>(&it->second);
            return v ? *v : QString();
        };
        if (textOf("HasCrop").toLower() != "false" && !textOf("CropLeft").isEmpty()) {
            const auto x = crNumber(textOf("CropLeft")), y = crNumber(textOf("CropTop")), r = crNumber(textOf("CropRight")), b = crNumber(textOf("CropBottom"));
            const auto angle = crNumber(textOf("CropAngle").isEmpty() ? QStringLiteral("0") : textOf("CropAngle"));
            if (x && y && r && b && angle && img::RawCrop{*x, *y, *r, *b, *angle}.valid())
                *crop = {*x, *y, *r, *b, *angle};
            else skipped << QStringLiteral("Crop");
        }
    }
    if (ignored) *ignored = skipped;
    if (applied) *applied = count;
    return next;
}

QByteArray saveCameraRawXmp(const img::CameraRaw& params, const img::RawCrop& crop)
{
    img::CameraRaw p = params;
    // Les réglages par nom, dans l'ordre alphabétique (PhotoCraft : BTreeMap)
    std::map<QString, QString> texts;
    std::map<QString, QStringList> seqs;
    if (crop.valid() && crop != img::RawCrop{}) {
        texts["HasCrop"] = "True";
        texts["CropLeft"] = QString::number(crop.left, 'g', 12);
        texts["CropTop"] = QString::number(crop.top, 'g', 12);
        texts["CropRight"] = QString::number(crop.right, 'g', 12);
        texts["CropBottom"] = QString::number(crop.bottom, 'g', 12);
        texts["CropAngle"] = QString::number(crop.angle, 'g', 12);
    }
    texts[QStringLiteral("Version")] = QStringLiteral("18.4");
    texts[QStringLiteral("ProcessVersion")] = QStringLiteral("15.4");
    texts[QStringLiteral("WhiteBalance")] = p.temperature != 0 || p.tint != 0 ? QStringLiteral("Custom") : QStringLiteral("As Shot");
    for (const XmpScalar& s : kScalars) {
        const float v = *s.field(p);
        const QString name = QLatin1String(s.name);
        if (name == QLatin1String("Exposure2012")) texts[name] = crSigned(v, 2);
        else if (name == QLatin1String("SharpenRadius")) texts[name] = crSigned(v, 1);
        else if (s.lo < 0) texts[name] = crSigned(std::round(v), 0);
        else texts[name] = QString::number(static_cast<double>(std::round(v)), 'f', 0);
    }
    texts[QStringLiteral("PostCropVignetteStyle")] = QString::number(p.vignetteStyle == img::CrVignetteStyle::HighlightPriority ? 1
                                                                      : p.vignetteStyle == img::CrVignetteStyle::ColorPriority  ? 2
                                                                                                                                 : 3);
    texts[QStringLiteral("ToneCurveName2012")] = QStringLiteral("Custom");
    texts[QStringLiteral("HasSettings")] = QStringLiteral("True");
    for (const auto& [name, member] : kCurves) {
        auto pts = p.*member;
        if (pts.empty()) pts = {{0, 0}, {255, 255}};
        QStringList items;
        for (const auto& q : pts) items << QStringLiteral("%1, %2").arg(std::round(q[0])).arg(std::round(q[1]));
        seqs[QLatin1String(name)] = items;
    }
    const auto esc = [](QString s) { return s.toHtmlEscaped(); };
    QString out = QStringLiteral("<x:xmpmeta xmlns:x=\"adobe:ns:meta/\" x:xmptk=\"Imagine\">\n <rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">\n"
                                 "  <rdf:Description rdf:about=\"\"\n    xmlns:crs=\"%1\"").arg(kCrsNs);
    for (const auto& [name, text] : texts) out += QStringLiteral("\n   crs:%1=\"%2\"").arg(name, esc(text));
    out += QStringLiteral(">\n");
    for (const auto& [name, items] : seqs) {
        out += QStringLiteral("   <crs:%1>\n    <rdf:Seq>\n").arg(name);
        for (const QString& item : items) out += QStringLiteral("     <rdf:li>%1</rdf:li>\n").arg(esc(item));
        out += QStringLiteral("    </rdf:Seq>\n   </crs:%1>\n").arg(name);
    }
    out += QStringLiteral("  </rdf:Description>\n </rdf:RDF>\n</x:xmpmeta>\n");
    return out.toUtf8();
}

CameraRawDialog* currentCameraRawDialog() { return gCurrent; }

FilterFn cameraRawFilter(const img::CameraRaw& p, uint32_t seed)
{
    // Le calque entier, même hors du document (PhotoCraft : la zone de travail et le contenu du calque) ; l'alpha ne
    // change pas. Sur les couleurs exactes du document en RVB, au-delà de 1 en 32 bits
    const auto run = [p, seed](img::FloatImage& px, int w, int h, bool floatDoc) {
        std::vector<float> alpha(static_cast<size_t>(w) * h);
        for (size_t i = 0; i < alpha.size(); ++i) alpha[i] = px[i * 4 + 3];
        img::cameraRawDevelop(px, w, h, p, {.seed = seed, .encodingGamma = p.encodingGamma}, floatDoc);
        for (size_t i = 0; i < alpha.size(); ++i) px[i * 4 + 3] = alpha[i];
    };
    return FilterFn{[run](img::FloatImage& px, int w, int h, int, int) { run(px, w, h, false); }, img::FilterReach::Layer,
                    img::FilterExact{img::FilterSamples::Rgb, [run](img::FloatImage& px, img::FloatImage&, const img::DocumentColor& c, int w, int h, int, int) {
                                         run(px, w, h, c.format.sample == img::SampleType::F32);
                                     }, {}}};
}

std::optional<LastFilter> runCameraRawFilter(QWidget* parent, Session* session)
{
    if (!session->canAdjust()) return std::nullopt;
    CameraRawDialog dlg(parent, session);
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    const img::CameraRaw p = dlg.settings();
    if (p.isIdentity()) return std::nullopt; // rien à faire (PhotoCraft)
    const FilterFn fn = cameraRawFilter(p, imposedFilterSeed());
    const QString label = QObject::tr("Filtre de développement RAW");
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = session->applyFilterNow(makeFilter(session, fn), label);
    QApplication::restoreOverrideCursor();
    if (!ok) return std::nullopt;
    return LastFilter{.name = label, .fn = fn, .rgbOrGray = true};
}
