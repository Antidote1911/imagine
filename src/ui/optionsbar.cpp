#include "optionsbar.h"

#include "blendcombo.h"
#include "icons.h"

#include <QBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QStandardItemModel>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QToolButton>
#include <QWidgetAction>

#include <cmath>

namespace {

QHBoxLayout* row(QWidget* page)
{
    auto* l = new QHBoxLayout(page);
    l->setContentsMargins(4, 0, 4, 0);
    l->setSpacing(6);
    return l;
}

QToolButton* iconButton(const char* icon, const QString& tip, bool enabled)
{
    auto* b = new QToolButton;
    b->setIcon(icons::get(QLatin1String(icon)));
    b->setToolTip(tip);
    b->setAutoRaise(true);
    b->setEnabled(enabled);
    return b;
}

QSpinBox* percent(int value, bool enabled = true)
{
    auto* s = new QSpinBox;
    s->setRange(1, 100);
    s->setValue(value);
    s->setSuffix(QStringLiteral(" %"));
    s->setEnabled(enabled);
    s->setFixedWidth(64);
    return s;
}

QComboBox* fixedCombo(const QStringList& items)
{
    auto* c = new QComboBox;
    c->addItems(items);
    c->setEnabled(false); // pas encore fait
    return c;
}

QCheckBox* fixedCheck(const QString& text)
{
    auto* c = new QCheckBox(text);
    c->setEnabled(false); // pas encore fait
    return c;
}

// Aperçu d'un dégradé de a vers b, pour les boutons de forme et le sélecteur de dégradé.
QIcon gradientIcon(img::GradientType type, const QColor& a, const QColor& b, QSize size)
{
    QImage im(size, QImage::Format_RGB32);
    const img::PointF center{size.width() / 2.0f, size.height() / 2.0f};
    const bool fromCenter = type != img::GradientType::Linear;
    const img::PointF p0 = fromCenter ? center : img::PointF{1, center.y}, p1{static_cast<float>(size.width()) - 1, center.y};
    for (int y = 0; y < size.height(); ++y) {
        for (int x = 0; x < size.width(); ++x) {
            const float t = img::gradientPosition(type, p0, p1, static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
            im.setPixelColor(x, y, QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
                                                    a.blueF() + (b.blueF() - a.blueF()) * t));
        }
    }
    QPainter p(&im);
    p.setPen(QColor(0x1c, 0x1c, 0x1e));
    p.drawRect(0, 0, size.width() - 1, size.height() - 1);
    return QIcon(QPixmap::fromImage(im));
}

QFrame* separator()
{
    auto* f = new QFrame;
    f->setFrameShape(QFrame::VLine);
    f->setStyleSheet(QStringLiteral("color: #1c1c1e;"));
    return f;
}

} // namespace

OptionsBar::OptionsBar(ToolState* tools, QWidget* parent) : QToolBar(tr("Options"), parent), tools_(tools)
{
    setObjectName(QStringLiteral("options"));
    setMovable(false);
    setFixedHeight(36);

    toolIcon_ = iconButton("brush", tr("Sélecteur d'outils prédéfinis"), false);
    addWidget(toolIcon_);
    addWidget(separator());

    stack_ = new QStackedWidget;
    stack_->addWidget(brushPage(brush_, &tools_->brush, false));
    stack_->addWidget(brushPage(eraser_, &tools_->eraser, true));
    selectPage(marquee_, true);
    selectPage(lasso_, false);
    stack_->addWidget(marquee_.widget);
    stack_->addWidget(lasso_.widget);
    stack_->addWidget(move_ = movePage());
    stack_->addWidget(crop_ = cropPage());
    stack_->addWidget(transform_ = transformPage());
    stack_->addWidget(bucket_ = bucketPage());
    stack_->addWidget(gradient_ = gradientPage());
    stack_->addWidget(eyedropper_ = eyedropperPage());
    stack_->addWidget(hand_ = viewPage(false));
    stack_->addWidget(zoom_ = viewPage(true));
    stack_->addWidget(empty_ = new QWidget);
    addWidget(stack_);
    refresh();
}

QWidget* OptionsBar::brushPage(BrushPage& page, img::BrushSettings* settings, bool eraser)
{
    page.settings = settings;
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);

    // Sélecteur de forme prédéfinie : aperçu de la taille, menu avec Taille et Dureté
    page.preset = new QToolButton;
    page.preset->setToolTip(tr("Sélecteur de formes prédéfinies"));
    page.preset->setPopupMode(QToolButton::InstantPopup);
    page.preset->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    page.preset->setIcon(icons::get(QStringLiteral("circle")));
    auto* popup = new QWidget;
    auto* grid = new QGridLayout(popup);
    const auto slider = [&](int rowIndex, const QString& label, int min, int max, const QString& suffix) {
        auto* s = new QSlider(Qt::Horizontal);
        auto* spin = new QSpinBox;
        s->setRange(min, max);
        s->setMinimumWidth(220);
        spin->setRange(min, max);
        spin->setSuffix(suffix);
        connect(s, &QSlider::valueChanged, spin, &QSpinBox::setValue);
        connect(spin, &QSpinBox::valueChanged, s, &QSlider::setValue);
        grid->addWidget(new QLabel(label), rowIndex, 0);
        grid->addWidget(spin, rowIndex, 1);
        grid->addWidget(s, rowIndex + 1, 0, 1, 2);
        return s;
    };
    page.size = slider(0, tr("Epaisseur :"), 1, 5000, tr(" px"));
    page.hardness = slider(2, tr("Dureté :"), 0, 100, QStringLiteral(" %"));
    auto* menu = new QMenu(page.preset);
    auto* action = new QWidgetAction(menu);
    action->setDefaultWidget(popup);
    menu->addAction(action);
    page.preset->setMenu(menu);
    l->addWidget(page.preset);
    l->addWidget(iconButton("settings", tr("Afficher ou masquer le panneau Paramètres de forme"), false));

    l->addWidget(new QLabel(tr("Mode :")));
    l->addWidget(fixedCombo(eraser ? QStringList{tr("Pinceau"), tr("Crayon"), tr("Carré")} : QStringList{tr("Normal")}));
    l->addWidget(new QLabel(tr("Opacité :")));
    l->addWidget(page.opacity = percent(100));
    l->addWidget(iconButton("pen", tr("Toujours utiliser la pression pour l'opacité"), false));
    l->addWidget(new QLabel(tr("Flux :")));
    l->addWidget(page.flow = percent(100));
    l->addWidget(iconButton("spray-can", tr("Activer l'effet de style aérographe"), false));
    l->addWidget(new QLabel(tr("Lissage :")));
    l->addWidget(percent(10, false));
    l->addWidget(iconButton("settings", tr("Options de lissage"), false));
    if (eraser) l->addWidget(fixedCheck(tr("Effacer de l'historique")));
    page.pressureSize = iconButton("pen", tr("Toujours utiliser la pression pour la taille"), true);
    page.pressureSize->setCheckable(true);
    l->addWidget(page.pressureSize);
    l->addWidget(iconButton("flip-horizontal-2", tr("Définir les options de symétrie pour la peinture"), false));
    l->addStretch();

    const auto apply = [this, &page] {
        if (syncing_) return;
        page.settings->size = static_cast<float>(page.size->value());
        page.settings->hardness = page.hardness->value() / 100.0f;
        page.settings->opacity = page.opacity->value() / 100.0f;
        page.settings->flow = page.flow->value() / 100.0f;
        page.settings->pressureSize = page.pressureSize->isChecked();
        page.preset->setText(QString::number(page.size->value()));
        emit changed();
    };
    connect(page.size, &QSlider::valueChanged, this, apply);
    connect(page.hardness, &QSlider::valueChanged, this, apply);
    connect(page.opacity, &QSpinBox::valueChanged, this, apply);
    connect(page.flow, &QSpinBox::valueChanged, this, apply);
    connect(page.pressureSize, &QToolButton::toggled, this, apply);
    return w;
}

void OptionsBar::selectPage(SelectPage& page, bool marquee)
{
    page.widget = new QWidget;
    QHBoxLayout* l = row(page.widget);
    const struct {
        const char* icon;
        QString tip;
    } ops[4] = {{"square", tr("Nouvelle sélection")},
                {"square-plus", tr("Ajouter à la sélection")},
                {"square-minus", tr("Soustraire de la sélection")},
                {"squares-intersect", tr("Sélectionner l'intersection")}};
    for (int i = 0; i < 4; ++i) {
        QToolButton* b = page.ops[i] = iconButton(ops[i].icon, ops[i].tip, true);
        b->setCheckable(true);
        b->setAutoExclusive(true);
        l->addWidget(b);
        connect(b, &QToolButton::toggled, this, [this, i](bool on) {
            if (syncing_ || !on) return;
            tools_->selectionOp = static_cast<img::Mask::Op>(i);
            emit changed();
        });
    }
    l->addWidget(separator());
    l->addWidget(new QLabel(tr("Contour progressif :")));
    auto* feather = new QSpinBox;
    feather->setSuffix(tr(" px"));
    feather->setFixedWidth(64);
    feather->setEnabled(false); // pas encore fait
    l->addWidget(feather);
    page.antialias = new QCheckBox(tr("Lissage"));
    l->addWidget(page.antialias);
    connect(page.antialias, &QCheckBox::toggled, this, [this](bool on) {
        if (syncing_) return;
        tools_->antialias = on;
        emit changed();
    });
    if (marquee) {
        l->addWidget(separator());
        l->addWidget(new QLabel(tr("Style :")));
        l->addWidget(fixedCombo({tr("Normal"), tr("Proportions fixes"), tr("Taille fixe")}));
        for (const QString& label : {tr("L :"), tr("H :")}) {
            auto* field = new QSpinBox;
            field->setFixedWidth(64);
            field->setEnabled(false); // pas encore fait
            l->addWidget(new QLabel(label));
            l->addWidget(field);
        }
    }
    l->addWidget(separator());
    auto* refine = new QPushButton(tr("Sélectionner et masquer…"));
    refine->setEnabled(false); // pas encore fait
    l->addWidget(refine);
    l->addStretch();
}

QWidget* OptionsBar::movePage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(fixedCheck(tr("Sélection automatique :")));
    l->addWidget(fixedCombo({tr("Calque"), tr("Groupe")}));
    l->addWidget(fixedCheck(tr("Options de transf.")));
    l->addStretch();
    return w;
}

QWidget* OptionsBar::cropPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(fixedCombo({tr("Rapport"), tr("L x H x Résolution"), tr("Rapport d'origine"), tr("1 : 1 (carré)"), tr("4 : 5 (8 : 10)"), tr("16 : 9")}));
    for (int i = 0; i < 2; ++i) {
        auto* field = new QSpinBox;
        field->setFixedWidth(56);
        field->setEnabled(false); // pas encore fait
        l->addWidget(field);
    }
    auto* clear = new QPushButton(tr("Effacer"));
    clear->setEnabled(false);
    l->addWidget(clear);
    l->addWidget(iconButton("ruler", tr("Désincliner l'image en traçant une ligne dessus"), false));
    l->addWidget(iconButton("grid-2x2", tr("Définir les options d'incrustation de l'outil Recadrage"), false));
    l->addWidget(iconButton("settings", tr("Définir d'autres options de recadrage"), false));
    l->addWidget(cropDelete_ = new QCheckBox(tr("Supprimer les pixels rognés")));
    l->addWidget(fixedCombo({tr("Remplissage : Arrière-plan (par défaut)"), tr("Remplissage génératif"), tr("Remplissage d'après le contenu")}));
    connect(cropDelete_, &QCheckBox::toggled, this, [this](bool on) {
        if (syncing_) return;
        tools_->cropDelete = on;
        emit changed();
    });
    l->addStretch();
    // À droite : annuler et valider le recadrage en cours
    QToolButton* cancel = iconButton("ban", tr("Annuler l'opération de recadrage en cours"), true);
    QToolButton* commit = iconButton("check", tr("Valider l'opération de recadrage en cours"), true);
    connect(cancel, &QToolButton::clicked, this, &OptionsBar::cropCancelRequested);
    connect(commit, &QToolButton::clicked, this, &OptionsBar::cropCommitRequested);
    l->addWidget(cancel);
    l->addWidget(commit);
    return w;
}

// Pendant une transformation manuelle, la barre montre ses valeurs à la place des réglages de l'outil :
// point de référence, X, Y, L, lien, H, angle, inclinaisons, interpolation, déformation, annuler, valider.
QWidget* OptionsBar::transformPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->setSpacing(3); // page chargée : elle doit tenir dans une fenêtre de 1200 px
    l->addWidget(iconButton("grid-2x2", tr("Emplacement du point de référence"), false));
    l->addWidget(fixedCheck(QString()));
    const auto field = [&](const QString& label, const QString& suffix, double lo, double hi, int decimals, int width) {
        if (!label.isEmpty()) l->addWidget(new QLabel(label));
        auto* f = new QDoubleSpinBox;
        f->setRange(lo, hi);
        f->setDecimals(decimals);
        f->setSuffix(suffix);
        f->setFixedWidth(width);
        f->setKeyboardTracking(false); // la valeur s'applique à Entrée ou en quittant le champ
        l->addWidget(f);
        return f;
    };
    constexpr double big = 1e7;
    transformX_ = field(tr("X :"), tr(" px"), -big, big, 1, 76);
    l->addWidget(iconButton("triangle", tr("Utiliser le positionnement relatif pour le point de référence"), false));
    transformY_ = field(tr("Y :"), tr(" px"), -big, big, 1, 76);
    transformW_ = field(tr("L :"), QStringLiteral(" %"), -100000, 100000, 1, 68);
    transformLink_ = iconButton("link", tr("Conserver les proportions"), true);
    transformLink_->setCheckable(true);
    l->addWidget(transformLink_);
    transformH_ = field(tr("H :"), QStringLiteral(" %"), -100000, 100000, 1, 68);
    l->addWidget(new QLabel(QStringLiteral("∠")));
    transformAngle_ = field(QString(), QStringLiteral(" °"), -180, 180, 1, 62);
    transformAngle_->setWrapping(true);
    l->addWidget(new QLabel(tr("H :")));
    transformSkewX_ = field(QString(), QStringLiteral(" °"), -80, 80, 1, 56);
    transformSkewX_->setToolTip(tr("Définir l'inclinaison horizontale"));
    transformSkewY_ = field(tr("V :"), QStringLiteral(" °"), -80, 80, 1, 56);
    transformSkewY_->setToolTip(tr("Définir l'inclinaison verticale"));
    l->addWidget(new QLabel(tr("Interpolation :")));
    transformMethod_ = new QComboBox;
    // Ordre de Photoshop ; les variantes de bicubique qui ne sont pas faites sont grisées
    transformMethod_->addItem(tr("Au plus proche"), static_cast<int>(img::Resample::Nearest));
    transformMethod_->addItem(tr("Bilinéaire"), static_cast<int>(img::Resample::Bilinear));
    transformMethod_->addItem(tr("Bicubique"), static_cast<int>(img::Resample::Bicubic));
    transformMethod_->addItem(tr("Bicubique plus lisse"), -1);
    transformMethod_->addItem(tr("Bicubique plus net"), -1);
    transformMethod_->addItem(tr("Bicubique automatique"), static_cast<int>(img::Resample::Bicubic));
    if (auto* model = qobject_cast<QStandardItemModel*>(transformMethod_->model()))
        for (int i : {3, 4}) model->item(i)->setEnabled(false);
    transformMethod_->setCurrentIndex(5);
    transformMethod_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    transformMethod_->setMinimumContentsLength(14);
    l->addWidget(transformMethod_);
    l->addWidget(iconButton("spline", tr("Passer du mode Transformation manuelle au mode Déformation"), false));
    l->addStretch();
    QToolButton* cancel = iconButton("ban", tr("Annuler la transformation (Echap)"), true);
    QToolButton* commit = iconButton("check", tr("Valider la transformation (Entrée)"), true);
    connect(cancel, &QToolButton::clicked, this, &OptionsBar::transformCancelRequested);
    connect(commit, &QToolButton::clicked, this, &OptionsBar::transformCommitRequested);
    l->addWidget(cancel);
    l->addWidget(commit);

    // Une valeur tapée change la transformation en cours
    const auto edited = [this](auto apply) {
        return [this, apply](double v) {
            if (syncing_ || !tools_->transform.active) return;
            apply(tools_->transform, v);
            emit transformEdited();
            refresh();
        };
    };
    connect(transformX_, &QDoubleSpinBox::valueChanged, this, edited([](TransformState& t, double v) { t.x = v; }));
    connect(transformY_, &QDoubleSpinBox::valueChanged, this, edited([](TransformState& t, double v) { t.y = v; }));
    const auto scale = [this](bool horizontal) {
        return [this, horizontal](TransformState& t, double v) {
            double s = v / 100;
            if (std::fabs(s) < 1e-3) s = s < 0 ? -1e-3 : 1e-3;
            double& mine = horizontal ? t.scaleX : t.scaleY;
            double& other = horizontal ? t.scaleY : t.scaleX;
            if (transformLink_->isChecked() && mine != 0) other *= s / mine; // proportions gardées
            mine = s;
        };
    };
    connect(transformW_, &QDoubleSpinBox::valueChanged, this, edited(scale(true)));
    connect(transformH_, &QDoubleSpinBox::valueChanged, this, edited(scale(false)));
    connect(transformAngle_, &QDoubleSpinBox::valueChanged, this, edited([](TransformState& t, double v) { t.angle = v; }));
    connect(transformSkewX_, &QDoubleSpinBox::valueChanged, this, edited([](TransformState& t, double v) { t.skewX = v; }));
    connect(transformSkewY_, &QDoubleSpinBox::valueChanged, this, edited([](TransformState& t, double v) { t.skewY = v; }));
    connect(transformLink_, &QToolButton::toggled, this, [this](bool on) {
        if (!syncing_) tools_->transform.link = on;
    });
    connect(transformMethod_, &QComboBox::currentIndexChanged, this, [this] {
        if (syncing_) return;
        tools_->transform.method = static_cast<img::Resample>(transformMethod_->currentData().toInt());
        emit transformEdited();
    });
    return w;
}

QWidget* OptionsBar::bucketPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(fixedCombo({tr("Premier plan"), tr("Motif")}));
    l->addWidget(separator());
    l->addWidget(new QLabel(tr("Mode :")));
    l->addWidget(bucketMode_ = new QComboBox);
    fillBlendModes(bucketMode_);
    l->addWidget(new QLabel(tr("Opacité :")));
    l->addWidget(bucketOpacity_ = percent(100));
    l->addWidget(new QLabel(tr("Tolérance :")));
    bucketTolerance_ = new QSpinBox;
    bucketTolerance_->setRange(0, 255);
    bucketTolerance_->setFixedWidth(56);
    l->addWidget(bucketTolerance_);
    l->addWidget(bucketAntialias_ = new QCheckBox(tr("Lissage")));
    l->addWidget(bucketContiguous_ = new QCheckBox(tr("Pixels contigus")));
    l->addWidget(bucketAllLayers_ = new QCheckBox(tr("Tous les calques")));
    l->addStretch();

    const auto apply = [this] {
        if (syncing_) return;
        BucketSettings& b = tools_->bucket;
        b.mode = blendModeOf(bucketMode_);
        b.opacity = bucketOpacity_->value();
        b.tolerance = bucketTolerance_->value();
        b.antialias = bucketAntialias_->isChecked();
        b.contiguous = bucketContiguous_->isChecked();
        b.allLayers = bucketAllLayers_->isChecked();
        emit changed();
    };
    connect(bucketMode_, &QComboBox::currentIndexChanged, this, apply);
    connect(bucketOpacity_, &QSpinBox::valueChanged, this, apply);
    connect(bucketTolerance_, &QSpinBox::valueChanged, this, apply);
    for (QCheckBox* c : {bucketAntialias_, bucketContiguous_, bucketAllLayers_}) connect(c, &QCheckBox::toggled, this, apply);
    return w;
}

QWidget* OptionsBar::gradientPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    // Sélecteur de dégradé : montre le dégradé utilisé (premier plan vers arrière-plan) ; l'éditeur reste à faire
    gradientPreview_ = new QToolButton;
    gradientPreview_->setToolTip(tr("Cliquez pour modifier le dégradé"));
    gradientPreview_->setIconSize(QSize(72, 16));
    gradientPreview_->setEnabled(false);
    l->addWidget(gradientPreview_);
    l->addWidget(separator());
    const QString names[5] = {tr("Dégradé linéaire"), tr("Dégradé radial"), tr("Dégradé incliné"), tr("Dégradé réfléchi"), tr("Dégradé en losange")};
    for (int i = 0; i < 5; ++i) {
        QToolButton* b = gradientTypes_[i] = new QToolButton;
        b->setIcon(gradientIcon(static_cast<img::GradientType>(i), Qt::black, Qt::white, QSize(18, 18)));
        b->setToolTip(names[i]);
        b->setAutoRaise(true);
        b->setCheckable(true);
        b->setAutoExclusive(true);
        l->addWidget(b);
        connect(b, &QToolButton::toggled, this, [this, i](bool on) {
            if (syncing_ || !on) return;
            tools_->gradient.type = static_cast<img::GradientType>(i);
            emit changed();
        });
    }
    l->addWidget(separator());
    l->addWidget(new QLabel(tr("Mode :")));
    l->addWidget(gradientMode_ = new QComboBox);
    fillBlendModes(gradientMode_);
    l->addWidget(new QLabel(tr("Opacité :")));
    l->addWidget(gradientOpacity_ = percent(100));
    l->addWidget(gradientReverse_ = new QCheckBox(tr("Inverser")));
    l->addWidget(gradientDither_ = new QCheckBox(tr("Simuler")));
    l->addWidget(fixedCheck(tr("Transparence")));
    l->addStretch();

    const auto apply = [this] {
        if (syncing_) return;
        GradientSettings& g = tools_->gradient;
        g.mode = blendModeOf(gradientMode_);
        g.opacity = gradientOpacity_->value();
        g.reverse = gradientReverse_->isChecked();
        g.dither = gradientDither_->isChecked();
        emit changed();
    };
    connect(gradientMode_, &QComboBox::currentIndexChanged, this, apply);
    connect(gradientOpacity_, &QSpinBox::valueChanged, this, apply);
    connect(gradientReverse_, &QCheckBox::toggled, this, apply);
    connect(gradientDither_, &QCheckBox::toggled, this, apply);
    return w;
}

QWidget* OptionsBar::eyedropperPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(new QLabel(tr("Taille :")));
    l->addWidget(fixedCombo({tr("Echantillon ponctuel")}));
    l->addWidget(new QLabel(tr("Echantillon :")));
    l->addWidget(fixedCombo({tr("Tous les calques")}));
    l->addWidget(fixedCheck(tr("Afficher le cercle d'échantillonnage")));
    l->addStretch();
    return w;
}

QWidget* OptionsBar::viewPage(bool zoomTool)
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    if (zoomTool) {
        zoomIn_ = iconButton("zoom-in", tr("Zoom avant"), true);
        zoomOut_ = iconButton("zoom-out", tr("Zoom arrière"), true);
        for (QToolButton* b : {zoomIn_, zoomOut_}) {
            b->setCheckable(true);
            b->setAutoExclusive(true);
            l->addWidget(b);
        }
        connect(zoomOut_, &QToolButton::toggled, this, [this](bool out) {
            if (syncing_) return;
            tools_->zoomOut = out;
            emit changed();
        });
        l->addWidget(fixedCheck(tr("Redimensionner les fenêtres")));
        l->addWidget(fixedCheck(tr("Zoom toutes fenêtres")));
        l->addWidget(fixedCheck(tr("Zoom dynamique")));
    } else {
        l->addWidget(fixedCheck(tr("Défilement de toutes les fenêtres")));
    }
    auto* actual = new QPushButton(QStringLiteral("100 %"));
    auto* fit = new QPushButton(tr("Taille écran"));
    auto* fill = new QPushButton(tr("Plein écran"));
    fill->setEnabled(false); // pas encore fait
    connect(actual, &QPushButton::clicked, this, &OptionsBar::zoomActualRequested);
    connect(fit, &QPushButton::clicked, this, &OptionsBar::fitOnScreenRequested);
    l->addWidget(actual);
    l->addWidget(fit);
    l->addWidget(fill);
    l->addStretch();
    return w;
}

void OptionsBar::syncBrush(BrushPage& page)
{
    const img::BrushSettings& b = *page.settings;
    page.size->setValue(static_cast<int>(std::lround(b.size)));
    page.hardness->setValue(static_cast<int>(std::lround(b.hardness * 100)));
    page.opacity->setValue(static_cast<int>(std::lround(b.opacity * 100)));
    page.flow->setValue(static_cast<int>(std::lround(b.flow * 100)));
    page.pressureSize->setChecked(b.pressureSize);
    page.preset->setText(QString::number(page.size->value()));
}

void OptionsBar::refresh()
{
    syncing_ = true;
    syncBrush(brush_);
    syncBrush(eraser_);
    (tools_->zoomOut ? zoomOut_ : zoomIn_)->setChecked(true);
    for (SelectPage* page : {&marquee_, &lasso_}) {
        page->ops[static_cast<int>(tools_->selectionOp)]->setChecked(true);
        page->antialias->setChecked(tools_->antialias);
    }
    // Comme dans Photoshop : le lissage ne concerne pas les rectangles
    marquee_.antialias->setEnabled(tools_->tool == Tool::EllipseMarquee);
    cropDelete_->setChecked(tools_->cropDelete);
    const BucketSettings& b = tools_->bucket;
    selectBlendMode(bucketMode_, b.mode);
    bucketOpacity_->setValue(b.opacity);
    bucketTolerance_->setValue(b.tolerance);
    bucketAntialias_->setChecked(b.antialias);
    bucketContiguous_->setChecked(b.contiguous);
    bucketAllLayers_->setChecked(b.allLayers);
    const GradientSettings& g = tools_->gradient;
    gradientTypes_[static_cast<int>(g.type)]->setChecked(true);
    selectBlendMode(gradientMode_, g.mode);
    gradientOpacity_->setValue(g.opacity);
    gradientReverse_->setChecked(g.reverse);
    gradientDither_->setChecked(g.dither);
    gradientPreview_->setIcon(gradientIcon(img::GradientType::Linear, tools_->foreground, tools_->background, QSize(72, 16)));
    const TransformState& t = tools_->transform;
    transformX_->setValue(t.x);
    transformY_->setValue(t.y);
    transformW_->setValue(t.scaleX * 100);
    transformH_->setValue(t.scaleY * 100);
    transformAngle_->setValue(t.angle);
    transformSkewX_->setValue(t.skewX);
    transformSkewY_->setValue(t.skewY);
    transformLink_->setChecked(t.link);
    if (transformMethod_->currentData().toInt() != static_cast<int>(t.method))
        transformMethod_->setCurrentIndex(transformMethod_->findData(static_cast<int>(t.method)));
    syncing_ = false;

    if (t.active) {
        stack_->setCurrentWidget(transform_);
        toolIcon_->setIcon(icons::get(QStringLiteral("move-diagonal")));
        return;
    }
    toolIcon_->setIcon(icons::get(QLatin1String(toolInfo(tools_->tool).icon)));
    switch (tools_->tool) {
    case Tool::Brush: stack_->setCurrentIndex(0); break;
    case Tool::Eraser: stack_->setCurrentIndex(1); break;
    case Tool::Move: stack_->setCurrentWidget(move_); break;
    case Tool::RectMarquee:
    case Tool::EllipseMarquee:
    case Tool::SingleRowMarquee:
    case Tool::SingleColumnMarquee: stack_->setCurrentWidget(marquee_.widget); break;
    case Tool::Lasso:
    case Tool::PolygonLasso: stack_->setCurrentWidget(lasso_.widget); break;
    case Tool::Crop: stack_->setCurrentWidget(crop_); break;
    case Tool::PaintBucket: stack_->setCurrentWidget(bucket_); break;
    case Tool::Gradient: stack_->setCurrentWidget(gradient_); break;
    case Tool::Eyedropper: stack_->setCurrentWidget(eyedropper_); break;
    case Tool::Hand: stack_->setCurrentWidget(hand_); break;
    case Tool::Zoom: stack_->setCurrentWidget(zoom_); break;
    default: stack_->setCurrentWidget(empty_); break;
    }
}
