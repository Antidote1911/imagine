#include "camerarawdialog.h"

#include "curveeditor.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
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

// L'aperçu : l'image développée (ou celle d'avant), ajustée à la place
class CameraRawPreview : public QWidget {
public:
    explicit CameraRawPreview(CameraRawDialog* dlg) : dlg_(dlg)
    {
        setObjectName(QStringLiteral("cameraRawView"));
        setMinimumSize(480, 360);
        setAttribute(Qt::WA_OpaquePaintEvent);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), palette().color(QPalette::Window).darker(115));
        const QImage& im = dlg_->image();
        if (im.isNull()) return;
        const double s = std::min({(width() - 20.0) / im.width(), (height() - 20.0) / im.height(), 4.0});
        const QSizeF size(im.width() * s, im.height() * s);
        const QRectF target(QPointF((width() - size.width()) / 2, (height() - size.height()) / 2), size);
        p.save();
        p.setClipRect(target);
        const int c = 8;
        for (int y = static_cast<int>(target.top()); y < target.bottom(); y += c)
            for (int x = static_cast<int>(target.left()); x < target.right(); x += c)
                p.fillRect(x, y, c, c, ((x / c + y / c) & 1) ? QColor(204, 204, 204) : Qt::white);
        p.restore();
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(target, im);
    }

private:
    CameraRawDialog* dlg_;
};

// L'histogramme RVB de l'image développée, en tête de la colonne des réglages
class CameraRawHistogram : public QWidget {
public:
    CameraRawHistogram()
    {
        setObjectName(QStringLiteral("cameraRawHistogram"));
        setFixedHeight(110);
    }
    void setImage(const QImage& im)
    {
        for (auto& h : hist_) h.fill(0);
        for (int y = 0; y < im.height(); ++y) {
            const uchar* line = im.constScanLine(y);
            for (int x = 0; x < im.width(); ++x) {
                const uchar a = line[x * 4 + 3];
                if (a == 0) continue;
                for (int c = 0; c < 3; ++c) ++hist_[c][std::min(255, line[x * 4 + c] * 255 / a)];
            }
        }
        update();
    }
    const std::array<std::array<int, 256>, 3>& counts() const { return hist_; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor(30, 30, 30));
        int top = 1;
        for (const auto& h : hist_)
            for (int i = 1; i < 255; ++i) top = std::max(top, h[i]); // les extrêmes écrêtés n'écrasent pas le reste
        p.setCompositionMode(QPainter::CompositionMode_Plus);
        const QColor colors[3] = {QColor(200, 40, 40), QColor(40, 180, 40), QColor(40, 80, 220)};
        for (int c = 0; c < 3; ++c) {
            QPainterPath path(QPointF(0, height()));
            for (int i = 0; i < 256; ++i) {
                const double x = i * (width() - 1) / 255.0, v = std::min(1.0, static_cast<double>(hist_[c][i]) / top);
                path.lineTo(x, height() - v * (height() - 4));
            }
            path.lineTo(width(), height());
            p.fillPath(path, colors[c]);
        }
    }

private:
    std::array<std::array<int, 256>, 3> hist_{};
};

CameraRawDialog::CameraRawDialog(QWidget* parent, Session* session) : QDialog(parent), session_(session)
{
    gCurrent = this;
    setObjectName(QStringLiteral("cameraRawDialog"));
    const img::Layer* layer = session->doc().activeLayer();
    setWindowTitle(tr("Filtre de développement RAW (%1)").arg(layer ? QString::fromStdString(layer->name) : QString()));
    // La copie réduite du calque : 900 pixels de côté au plus (PhotoCraft PROXY_SIDE), les rayons gardés à l'échelle
    {
        const img::Rect b = session->doc().bounds();
        const img::Plane* target = session->paintTarget();
        std::vector<uint8_t> full(static_cast<size_t>(b.w) * static_cast<size_t>(b.h) * 4);
        target->pixels.readRect(b.translated(-target->x, -target->y), full.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
        const double scale = std::min(1.0, 900.0 / std::max({b.w, b.h, 1}));
        pw_ = std::max(1, static_cast<int>(std::lround(b.w * scale)));
        ph_ = std::max(1, static_cast<int>(std::lround(b.h * scale)));
        pixelScale_ = static_cast<float>(static_cast<double>(pw_) / std::max(1, b.w));
        proxy_.assign(static_cast<size_t>(pw_) * ph_ * 4, 0);
        for (int y = 0; y < ph_; ++y) {
            const int y0 = y * b.h / ph_, y1 = std::max(y0 + 1, (y + 1) * b.h / ph_);
            for (int x = 0; x < pw_; ++x) {
                const int x0 = x * b.w / pw_, x1 = std::max(x0 + 1, (x + 1) * b.w / pw_);
                double acc[4] = {0, 0, 0, 0};
                for (int yy = y0; yy < y1; ++yy)
                    for (int xx = x0; xx < x1; ++xx)
                        for (int c = 0; c < 4; ++c) acc[c] += full[(static_cast<size_t>(yy) * b.w + xx) * 4 + c];
                const double n = static_cast<double>((y1 - y0) * (x1 - x0)), a = acc[3] / n / 255;
                float* o = &proxy_[(static_cast<size_t>(y) * pw_ + x) * 4];
                for (int c = 0; c < 3; ++c) o[c] = a > 0 ? static_cast<float>(std::min(acc[c] / n / 255 / a, 1.0)) : 0;
                o[3] = static_cast<float>(a);
            }
        }
        before_ = QImage(pw_, ph_, QImage::Format_RGBA8888_Premultiplied);
        for (int y = 0; y < ph_; ++y) {
            uchar* line = before_.scanLine(y);
            for (int x = 0; x < pw_; ++x) {
                const float* q = &proxy_[(static_cast<size_t>(y) * pw_ + x) * 4];
                for (int c = 0; c < 3; ++c) line[x * 4 + c] = static_cast<uchar>(std::lround(std::clamp(q[c] * q[3], 0.0f, 1.0f) * 255));
                line[x * 4 + 3] = static_cast<uchar>(std::lround(q[3] * 255));
            }
        }
        shown_ = before_;
    }

    auto* root = new QHBoxLayout(this);
    auto* left = new QVBoxLayout;
    view_ = new CameraRawPreview(this);
    left->addWidget(view_, 1);
    auto* bottom = new QHBoxLayout;
    beforeBox_ = new QCheckBox(tr("Avant"));
    beforeBox_->setObjectName(QStringLiteral("crBefore"));
    bottom->addWidget(beforeBox_);
    bottom->addStretch();
    left->addLayout(bottom);
    root->addLayout(left, 1);

    // La colonne des réglages : histogramme, menu des paramètres, sections
    auto* side = new QVBoxLayout;
    histogram_ = new CameraRawHistogram;
    side->addWidget(histogram_);
    auto* head = new QHBoxLayout;
    head->addWidget(new QLabel(tr("Paramètres")));
    head->addStretch();
    auto* menuButton = new QToolButton;
    menuButton->setObjectName(QStringLiteral("crSettingsMenu"));
    menuButton->setText(QStringLiteral("…"));
    menuButton->setToolTip(tr("Plus de paramètres d'image"));
    menuButton->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(menuButton);
    connect(menu->addAction(tr("Rétablir l'ouverture")), &QAction::triggered, this, [this] { resetToOpen(); });
    connect(menu->addAction(tr("Rétablir les valeurs par défaut")), &QAction::triggered, this, [this] { resetToDefault(); });
    menu->addSeparator();
    connect(menu->addAction(tr("Charger les paramètres…")), &QAction::triggered, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Charger les paramètres"), QString(), tr("Paramètres Camera Raw (*.xmp)"));
        QString error;
        if (!path.isEmpty() && !loadSettings(path, &error)) QMessageBox::warning(this, tr("Charger les paramètres"), error);
    });
    connect(menu->addAction(tr("Enregistrer les paramètres…")), &QAction::triggered, this, [this] {
        QString path = QFileDialog::getSaveFileName(this, tr("Enregistrer les paramètres"), QString(), tr("Paramètres Camera Raw (*.xmp)"));
        if (path.isEmpty()) return;
        if (!path.endsWith(QLatin1String(".xmp"), Qt::CaseInsensitive)) path += QStringLiteral(".xmp");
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
        addRow(s, QStringLiteral("tint"), tr("Teinte", "balance des blancs"), -100, 100, 1, [](const CR& p) { return p.tint; }, [](CR& p, float v) { p.tint = v; });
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

    history_ = {state_};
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
        history_.back() = state_;
    } else {
        history_.resize(historyAt_ + 1);
        history_.push_back(state_);
        historyAt_ = history_.size() - 1;
    }
    lastKey_ = key;
    lastAt_ = now;
    loading_ = true;
    encoded_->setText(encode(state_));
    loading_ = false;
    schedule();
}

void CameraRawDialog::setSettings(const img::CameraRaw& s, bool record)
{
    state_ = s;
    if (record) {
        history_.resize(historyAt_ + 1);
        history_.push_back(state_);
        historyAt_ = history_.size() - 1;
        lastKey_.clear();
    }
    syncWidgets();
    schedule();
}

void CameraRawDialog::syncWidgets()
{
    loading_ = true;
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
    state_ = history_[--historyAt_];
    lastKey_.clear();
    syncWidgets();
    schedule();
    return true;
}

bool CameraRawDialog::redo()
{
    if (historyAt_ + 1 >= history_.size()) return false;
    state_ = history_[++historyAt_];
    lastKey_.clear();
    syncWidgets();
    schedule();
    return true;
}

void CameraRawDialog::resetToOpen() { setSettings(open_); }
void CameraRawDialog::resetToDefault() { setSettings(img::CameraRaw{}); }
void CameraRawDialog::setBefore(bool on) { beforeBox_->setChecked(on); }

void CameraRawDialog::autoTone()
{
    // Auto d'après l'image d'avant (PhotoCraft : auto_tone sur les pixels du document)
    img::CameraRaw p = state_;
    img::cameraRawAutoTone(proxy_, p);
    setSettings(p);
}

void CameraRawDialog::schedule()
{
    if (pending_) return;
    pending_ = true;
    QTimer::singleShot(0, this, [this] {
        pending_ = false;
        develop();
    });
}

void CameraRawDialog::develop()
{
    if (beforeBox_->isChecked()) {
        shown_ = before_;
    } else {
        std::vector<float> px = proxy_;
        img::CrInputs in;
        in.pixelScale = pixelScale_;
        img::cameraRawDevelop(px, pw_, ph_, state_, in, session_->doc().color.format.sample == img::SampleType::F32);
        QImage im(pw_, ph_, QImage::Format_RGBA8888_Premultiplied);
        for (int y = 0; y < ph_; ++y) {
            uchar* line = im.scanLine(y);
            for (int x = 0; x < pw_; ++x) {
                const float* q = &px[(static_cast<size_t>(y) * pw_ + x) * 4];
                const float a = std::clamp(proxy_[(static_cast<size_t>(y) * pw_ + x) * 4 + 3], 0.0f, 1.0f); // l'alpha ne change pas
                for (int c = 0; c < 3; ++c) line[x * 4 + c] = static_cast<uchar>(std::lround(std::clamp(q[c], 0.0f, 1.0f) * a * 255));
                line[x * 4 + 3] = static_cast<uchar>(std::lround(a * 255));
            }
        }
        shown_ = im;
    }
    histogram_->setImage(shown_);
    view_->update();
}

FilterFn CameraRawDialog::filter() const { return cameraRawFilter(state_); }

bool CameraRawDialog::loadSettings(const QString& path, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = tr("Impossible de lire %1").arg(path);
        return false;
    }
    QStringList ignored;
    const auto p = loadCameraRawXmp(f.read(4 * 1024 * 1024 + 1), state_, &ignored, error);
    if (!p) return false;
    setSettings(*p);
    return true;
}

bool CameraRawDialog::saveSettings(const QString& path, QString* error) const
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(saveCameraRawXmp(state_)) < 0) {
        if (error) *error = tr("Impossible d'écrire %1").arg(path);
        return false;
    }
    return true;
}

// Les réglages en texte : « nom=valeur » séparés par « ; », les courbes « x,y x,y … », les valeurs par défaut omises
namespace {
std::vector<std::pair<QString, float*>> scalarFields(img::CameraRaw& p)
{
    std::vector<std::pair<QString, float*>> out{
        {QStringLiteral("temperature"), &p.temperature}, {QStringLiteral("tint"), &p.tint}, {QStringLiteral("exposure"), &p.exposure},
        {QStringLiteral("contrast"), &p.contrast}, {QStringLiteral("highlights"), &p.highlights}, {QStringLiteral("shadows"), &p.shadows},
        {QStringLiteral("whites"), &p.whites}, {QStringLiteral("blacks"), &p.blacks}, {QStringLiteral("texture"), &p.texture},
        {QStringLiteral("clarity"), &p.clarity}, {QStringLiteral("dehaze"), &p.dehaze}, {QStringLiteral("vibrance"), &p.vibrance},
        {QStringLiteral("saturation"), &p.saturation}, {QStringLiteral("curveHighlights"), &p.curveHighlights},
        {QStringLiteral("curveLights"), &p.curveLights}, {QStringLiteral("curveDarks"), &p.curveDarks}, {QStringLiteral("curveShadows"), &p.curveShadows},
        {QStringLiteral("gradeBlending"), &p.gradeBlending}, {QStringLiteral("gradeBalance"), &p.gradeBalance},
        {QStringLiteral("sharpenAmount"), &p.sharpenAmount}, {QStringLiteral("sharpenRadius"), &p.sharpenRadius},
        {QStringLiteral("sharpenDetail"), &p.sharpenDetail}, {QStringLiteral("sharpenMasking"), &p.sharpenMasking},
        {QStringLiteral("noiseLuminance"), &p.noiseLuminance}, {QStringLiteral("noiseLuminanceDetail"), &p.noiseLuminanceDetail},
        {QStringLiteral("noiseColor"), &p.noiseColor}, {QStringLiteral("noiseColorDetail"), &p.noiseColorDetail},
        {QStringLiteral("grainAmount"), &p.grainAmount}, {QStringLiteral("grainSize"), &p.grainSize}, {QStringLiteral("grainRoughness"), &p.grainRoughness},
        {QStringLiteral("vignetteAmount"), &p.vignetteAmount}, {QStringLiteral("vignetteMidpoint"), &p.vignetteMidpoint},
        {QStringLiteral("vignetteRoundness"), &p.vignetteRoundness}, {QStringLiteral("vignetteFeather"), &p.vignetteFeather},
        {QStringLiteral("vignetteHighlights"), &p.vignetteHighlights}, {QStringLiteral("shadowTint"), &p.shadowTint},
    };
    for (int i = 0; i < 3; ++i) {
        out.emplace_back(QStringLiteral("curveSplit%1").arg(i), &p.curveSplits[i]);
        out.emplace_back(QStringLiteral("calibrationHue%1").arg(i), &p.calibrationHue[i]);
        out.emplace_back(QStringLiteral("calibrationSat%1").arg(i), &p.calibrationSat[i]);
    }
    for (int k = 0; k < 8; ++k) {
        out.emplace_back(QStringLiteral("hslHue%1").arg(k), &p.hslHue[k]);
        out.emplace_back(QStringLiteral("hslSat%1").arg(k), &p.hslSat[k]);
        out.emplace_back(QStringLiteral("hslLum%1").arg(k), &p.hslLum[k]);
    }
    const std::pair<const char*, img::CrWheel*> wheels[4] = {{"gradeShadows", &p.gradeShadows}, {"gradeMidtones", &p.gradeMidtones},
                                                             {"gradeHighlights", &p.gradeHighlights}, {"gradeGlobal", &p.gradeGlobal}};
    for (const auto& [name, w] : wheels) {
        out.emplace_back(QLatin1String(name) + QStringLiteral("Hue"), &w->hue);
        out.emplace_back(QLatin1String(name) + QStringLiteral("Sat"), &w->sat);
        out.emplace_back(QLatin1String(name) + QStringLiteral("Lum"), &w->lum);
    }
    return out;
}
std::vector<std::pair<QString, std::vector<std::array<float, 2>>*>> curveFields(img::CameraRaw& p)
{
    return {{QStringLiteral("pointCurve"), &p.pointCurve},
            {QStringLiteral("pointCurveRed"), &p.pointCurveRed},
            {QStringLiteral("pointCurveGreen"), &p.pointCurveGreen},
            {QStringLiteral("pointCurveBlue"), &p.pointCurveBlue}};
}
} // namespace

QString CameraRawDialog::encode(const img::CameraRaw& s)
{
    img::CameraRaw p = s, d;
    const auto fp = scalarFields(p), fd = scalarFields(d);
    QStringList parts;
    for (size_t i = 0; i < fp.size(); ++i)
        if (*fp[i].second != *fd[i].second) parts << fp[i].first + QLatin1Char('=') + QString::number(*fp[i].second, 'g', 9);
    if (p.vignetteStyle != d.vignetteStyle) parts << QStringLiteral("vignetteStyle=%1").arg(static_cast<int>(p.vignetteStyle));
    for (const auto& [name, curve] : curveFields(p)) {
        if (curve->empty()) continue;
        QStringList pts;
        for (const auto& q : *curve) pts << QString::number(q[0], 'g', 9) + QLatin1Char(',') + QString::number(q[1], 'g', 9);
        parts << name + QLatin1Char('=') + pts.join(QLatin1Char(' '));
    }
    return parts.join(QLatin1Char(';'));
}

img::CameraRaw CameraRawDialog::decode(const QString& text)
{
    img::CameraRaw p;
    const auto fields = scalarFields(p);
    const auto curves = curveFields(p);
    for (const QString& part : text.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const qsizetype eq = part.indexOf(QLatin1Char('='));
        if (eq < 0) continue;
        const QString name = part.left(eq), value = part.mid(eq + 1);
        if (name == QLatin1String("vignetteStyle")) {
            p.vignetteStyle = static_cast<img::CrVignetteStyle>(std::clamp(value.toInt(), 0, 2));
            continue;
        }
        bool done = false;
        for (const auto& [n, f] : fields)
            if (n == name) {
                bool ok = false;
                const float v = value.toFloat(&ok);
                if (ok && std::isfinite(v)) *f = v;
                done = true;
                break;
            }
        if (done) continue;
        for (const auto& [n, c] : curves)
            if (n == name) {
                std::vector<std::array<float, 2>> pts;
                for (const QString& q : value.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
                    const QStringList xy = q.split(QLatin1Char(','));
                    if (xy.size() == 2) pts.push_back({xy[0].toFloat(), xy[1].toFloat()});
                }
                if (img::crValidateCurve(pts).empty()) *c = pts;
            }
    }
    return p;
}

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
    if (v.compare(QLatin1String("false"), Qt::CaseInsensitive) == 0 || crNumber(v) == 0.0f) return true;
    if (name == QLatin1String("GrainSeed")) return true;
    if (name == QLatin1String("VignetteMidpoint")) return crNumber(v) == 50.0f;
    if (name == QLatin1String("PerspectiveScale")) return crNumber(v) == 100.0f;
    return name.startsWith(QLatin1String("Defringe")) && name.contains(QLatin1String("Hue"));
}
} // namespace

std::optional<img::CameraRaw> loadCameraRawXmp(const QByteArray& bytes, const img::CameraRaw& base, QStringList* ignored, QString* error)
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
            if (const auto v = crNumber(*text)) *scalar->field(next) = std::clamp(*v, scalar->lo, scalar->hi);
            else skipped << name;
        } else if (name == QLatin1String("PostCropVignetteStyle")) {
            const QString t = text->trimmed();
            if (t == QLatin1String("1")) next.vignetteStyle = img::CrVignetteStyle::HighlightPriority;
            else if (t == QLatin1String("2")) next.vignetteStyle = img::CrVignetteStyle::ColorPriority;
            else if (t == QLatin1String("3")) next.vignetteStyle = img::CrVignetteStyle::PaintOverlay;
            else skipped << name;
        } else if (!metadata && !neutralSetting(name, *text)) {
            skipped << name;
        }
    }
    if (ignored) *ignored = skipped;
    return next;
}

QByteArray saveCameraRawXmp(const img::CameraRaw& params)
{
    img::CameraRaw p = params;
    // Les réglages par nom, dans l'ordre alphabétique (PhotoCraft : BTreeMap)
    std::map<QString, QString> texts;
    std::map<QString, QStringList> seqs;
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

FilterFn cameraRawFilter(const img::CameraRaw& p)
{
    // Le calque entier, même hors du document (PhotoCraft : la zone de travail et le contenu du calque) ; l'alpha ne
    // change pas. Sur les couleurs exactes du document en RVB, au-delà de 1 en 32 bits
    const auto run = [p](img::FloatImage& px, int w, int h, bool floatDoc) {
        std::vector<float> alpha(static_cast<size_t>(w) * h);
        for (size_t i = 0; i < alpha.size(); ++i) alpha[i] = px[i * 4 + 3];
        img::cameraRawDevelop(px, w, h, p, {}, floatDoc);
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
    const FilterFn fn = cameraRawFilter(p);
    const QString label = QObject::tr("Filtre de développement RAW");
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = session->applyFilterNow(makeFilter(session, fn), label);
    QApplication::restoreOverrideCursor();
    if (!ok) return std::nullopt;
    return LastFilter{label, fn};
}
