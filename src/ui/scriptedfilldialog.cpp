#include "scriptedfilldialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QStandardItemModel>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {

constexpr int kSide = 256; // côté de l'aperçu, en pixels du motif

constexpr const char* kKeys[img::kPatternScripts] = {"brickFill", "crossWeave", "placeAlongPath", "randomFill", "spiral", "symmetryFill"};

constexpr const char* kSymmetries[img::kSymmetryTypes] = {
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "1 : réflexion axiale"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "2 : réflexion centrale"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "3 : rotation de 4 éléments autour du centre"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "4 : translation"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "5 : réflexion glissée"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "6 : dilatation"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "7 : rotation dilatée"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "8 : autre rotation dilatée"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "9 : rotation dilatée infinie"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "10 : frise par translation"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "11 : frise par réflexion glissée"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "12 : frise par réflexion verticale"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "13 : frise par réflexion horizontale"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "14 : frise par réflexion centrale"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "15 : frise par double réflexion"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "16 : frise par réflexion glissée et rotation"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "17 : papier peint P1"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "18 : papier peint P2"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "19 : papier peint PM"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "20 : papier peint PG"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "21 : papier peint PMM"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "22 : papier peint CM"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "23 : papier peint PMG"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "24 : papier peint PGG"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "25 : papier peint CMM"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "26 : papier peint P4"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "27 : papier peint P4M"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "28 : papier peint P4G"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "29 : papier peint P3"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "30 : papier peint P3M1"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "31 : papier peint P31M"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "32 : papier peint P6"),
    QT_TRANSLATE_NOOP("ScriptedFillDialog", "33 : papier peint P6M"),
};

struct Text {
    std::string_view key;
    const char *label, *unit;
};
constexpr Text kTexts[] = {
    {"patternScale", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Échelle du motif :"), ""},
    {"spacing", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Espacement :"), " px"},
    {"offsetBetweenRows", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Décalage entre les rangées :"), " %"},
    {"colorRandomness", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Variation aléatoire de la couleur :"), ""},
    {"brightnessRandomness", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Variation aléatoire de la luminosité :"), ""},
    {"patternRotateAngle", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Angle de rotation du motif :"), "°"},
    {"density", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Densité :"), " px"},
    {"minimumScaleFactor", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Facteur d'échelle minimal :"), ""},
    {"maximumScaleFactor", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Facteur d'échelle maximal :"), ""},
    {"maxDistanceFromPath", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Distance maximale du tracé :"), " px"},
    {"rotatePattern", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Faire pivoter le motif"), ""},
    {"ringSpacing", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Espacement des anneaux :"), " px"},
    {"patternSpacing", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Espacement des motifs :"), " px"},
    {"keepUpright", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Garder le motif droit"), ""},
    {"adjustSpacingToFit", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Ajuster l'espacement"), ""},
    {"angleFromPath", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Angle par rapport au tracé :"), "°"},
    {"distanceFromPath", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Distance du tracé :"), " px"},
    {"alternatePatterns", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Alterner les motifs"), ""},
    {"scaleProgression", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Progression de l'échelle :"), " %"},
    {"skipSymbolRotation", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Ignorer la rotation des symboles"), ""},
    {"symmetryType", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Type de symétrie :"), ""},
    {"translationAlongWidth", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Translation sur la largeur :"), " %"},
    {"translationAlongHeight", QT_TRANSLATE_NOOP("ScriptedFillDialog", "Translation sur la hauteur :"), " %"},
};

// Une ondulation qui traverse l'aperçu
std::vector<img::ScriptLine> sampleCurve()
{
    img::ScriptLine line;
    for (int i = 0; i <= 32; ++i) {
        const double t = i / 32.0;
        line.points.push_back({kSide * (0.1 + 0.8 * t), kSide * (0.5 - 0.25 * std::sin(t * 2 * std::numbers::pi))});
    }
    return {line};
}

} // namespace

QString ScriptedFillDialog::tr(const char* text) { return QCoreApplication::translate("ScriptedFillDialog", text); }

QString ScriptedFillDialog::scriptName(img::PatternScript script)
{
    switch (script) {
    case img::PatternScript::BrickFill: return tr("Remplissage de briques");
    case img::PatternScript::CrossWeave: return tr("Tissage croisé");
    case img::PatternScript::PlaceAlongPath: return tr("Placer le long du tracé");
    case img::PatternScript::RandomFill: return tr("Remplissage aléatoire");
    case img::PatternScript::Spiral: return tr("Spirale");
    case img::PatternScript::SymmetryFill: return tr("Remplissage symétrique");
    }
    return {};
}

ScriptedFillDialog::ScriptedFillDialog(QWidget* parent, img::PatternScript script, const img::Pattern& pattern, bool onPath,
                                       const std::map<std::string, double, std::less<>>* given)
    : QDialog(parent), script_(script), pattern_(pattern), onPath_(onPath)
{
    setObjectName(QStringLiteral("scriptedFillDialog"));
    setWindowTitle(scriptName(script));
    auto* columns = new QHBoxLayout(this);
    preview_ = new QLabel;
    preview_->setObjectName(QStringLiteral("scriptPreview"));
    preview_->setFixedSize(kSide, kSide);
    columns->addWidget(preview_, 0, Qt::AlignTop);
    auto* form = new QGridLayout;
    columns->addLayout(form, 1);

    preset_ = new QComboBox;
    preset_->setObjectName(QStringLiteral("scriptPreset"));
    preset_->addItem(tr("Par défaut"), true);
    preset_->insertSeparator(1);
    for (const QString& name : {tr("Charger un préréglage…"), tr("Enregistrer le préréglage…"), tr("Supprimer le préréglage…")}) {
        preset_->addItem(name);
        if (auto* model = qobject_cast<QStandardItemModel*>(preset_->model())) model->item(preset_->count() - 1)->setEnabled(false);
    }
    preset_->insertSeparator(preset_->count());
    preset_->addItem(tr("Personnalisé"), false);
    form->addWidget(new QLabel(tr("Préréglage :")), 0, 0);
    form->addWidget(preset_, 0, 1, 1, 2);
    connect(preset_, &QComboBox::activated, this, [this](int index) {
        if (index == 0) setAll([](const Row& r) { return r.control.value; });
        refresh();
    });

    const QSettings settings;
    int line = 1;
    for (const img::ScriptControl& c : img::scriptControls(script, pattern.width, pattern.height)) {
        const auto text = std::ranges::find(kTexts, c.key, &Text::key);
        const QString name = QString::fromUtf8(c.key.data(), static_cast<qsizetype>(c.key.size()));
        const auto asked = given ? given->find(c.key) : std::map<std::string, double, std::less<>>::const_iterator{};
        const double start = c.clamp(given ? asked != given->end() ? asked->second : c.value : settings.value(key(c.key), c.value).toDouble());
        Row row{c, {}, {}, {}};
        if (c.toggle) {
            auto* box = new QCheckBox(tr(text->label));
            box->setObjectName(name);
            box->setChecked(start >= 0.5);
            form->addWidget(box, line++, 0, 1, 3);
            connect(box, &QCheckBox::toggled, this, &ScriptedFillDialog::changed);
            row.get = [box] { return box->isChecked() ? 1.0 : 0.0; };
            row.set = [box](double v) { box->setChecked(v >= 0.5); };
            row.widgets = {box};
        } else if (c.key == "symmetryType") {
            auto* list = new QComboBox;
            list->setObjectName(name);
            for (const char* type : kSymmetries) list->addItem(tr(type));
            list->setCurrentIndex(static_cast<int>(std::lround(start)) - 1);
            auto* label = new QLabel(tr(text->label));
            label->setBuddy(list);
            form->addWidget(label, line, 0);
            form->addWidget(list, line++, 1, 1, 2);
            connect(list, &QComboBox::currentIndexChanged, this, &ScriptedFillDialog::changed);
            row.get = [list] { return list->currentIndex() + 1.0; };
            row.set = [list](double v) { list->setCurrentIndex(static_cast<int>(std::lround(v)) - 1); };
            row.widgets = {label, list};
        } else {
            const double unit = std::pow(10.0, c.decimals);
            auto* label = new QLabel(tr(text->label));
            auto* slider = new QSlider(Qt::Horizontal);
            slider->setRange(static_cast<int>(std::lround(c.min * unit)), static_cast<int>(std::lround(c.max * unit)));
            slider->setMinimumWidth(140);
            slider->setAccessibleName(label->text());
            auto* field = new QDoubleSpinBox;
            field->setObjectName(name);
            field->setAccessibleName(label->text());
            field->setDecimals(c.decimals);
            field->setSingleStep(1 / unit);
            field->setRange(c.min, c.max);
            field->setSuffix(QString::fromUtf8(text->unit));
            field->setValue(start);
            slider->setValue(static_cast<int>(std::lround(start * unit)));
            label->setBuddy(field);
            form->addWidget(label, line, 0);
            form->addWidget(slider, line, 1);
            form->addWidget(field, line++, 2);
            connect(slider, &QSlider::valueChanged, field, [field, unit](int v) { field->setValue(v / unit); });
            connect(field, &QDoubleSpinBox::valueChanged, this, [this, slider, unit](double v) {
                const QSignalBlocker block(slider);
                slider->setValue(static_cast<int>(std::lround(v * unit)));
                changed();
            });
            row.get = [field] { return field->value(); };
            row.set = [field](double v) { field->setValue(v); };
            row.widgets = {label, slider, field};
        }
        rows_.push_back(std::move(row));
    }
    form->setRowStretch(line++, 1);
    preset_->setCurrentIndex(settings.value(key("preset"), true).toBool() && std::ranges::all_of(rows_, [](const Row& r) { return r.get() == r.control.value; }) ? 0
                                                                                                                                                             : preset_->count() - 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto* reset = buttons->addButton(tr("Réinitialiser"), QDialogButtonBox::ResetRole);
    reset->setObjectName(QStringLiteral("scriptReset"));
    form->addWidget(buttons, line, 0, 1, 3);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(reset, &QPushButton::clicked, this, [this, opened = values(), preset = preset_->currentIndex()] {
        setAll([&opened](const Row& r) { return opened.find(r.control.key)->second; });
        preset_->setCurrentIndex(preset);
        refresh();
    });
    refresh();
}

QString ScriptedFillDialog::key(std::string_view control) const
{
    return QStringLiteral("fillScript/%1/%2").arg(QLatin1String(kKeys[static_cast<int>(script_)]), QString::fromUtf8(control.data(), static_cast<qsizetype>(control.size())));
}

std::map<std::string, double, std::less<>> ScriptedFillDialog::values() const
{
    std::map<std::string, double, std::less<>> out;
    for (const Row& r : rows_) out.emplace(r.control.key, r.get());
    return out;
}

void ScriptedFillDialog::remember() const
{
    QSettings settings;
    for (const Row& r : rows_) settings.setValue(key(r.control.key), r.get());
    settings.setValue(key("preset"), preset_->currentIndex() == 0);
}

void ScriptedFillDialog::setAll(const std::function<double(const Row&)>& value)
{
    setting_ = true;
    for (const Row& r : rows_) r.set(value(r));
    setting_ = false;
}

// Une valeur changée à la main : le préréglage devient Personnalisé
void ScriptedFillDialog::changed()
{
    if (setting_) return;
    preset_->setCurrentIndex(preset_->count() - 1);
    refresh();
}

void ScriptedFillDialog::refresh()
{
    const auto now = values();
    for (const Row& r : rows_) {
        const std::string_view by = img::scriptGreyedBy(script_, r.control.key);
        const bool off = (!by.empty() && now.find(by)->second >= 0.5) || (r.control.key == "maxDistanceFromPath" && !onPath_);
        for (QWidget* w : r.widgets) w->setEnabled(!off);
    }
    img::ScriptedPattern fill{.script = script_, .values = now, .seed = 1, .path = {}};
    if (onPath_ && fill.usesPath()) fill.path = sampleCurve();
    const img::Rect area{0, 0, kSide, kSide};
    const auto px = img::renderScripted(fill, pattern_, nullptr, area, area, kSide / 2.0, kSide / 2.0);
    if (!px || px->empty()) return preview_->setText(tr("Pas d'aperçu"));
    QImage image(kSide, kSide, QImage::Format_RGB32);
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            const auto& q = (*px)[static_cast<size_t>(y * kSide + x)];
            const auto over = [&q](size_t k) { return static_cast<int>(std::lround(std::clamp(q[k] * q[3] + 1 - q[3], 0.f, 1.f) * 255)); };
            image.setPixel(x, y, qRgb(over(0), over(1), over(2)));
        }
    preview_->setPixmap(QPixmap::fromImage(image));
}
