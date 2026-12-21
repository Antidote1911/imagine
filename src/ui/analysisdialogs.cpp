#include "analysisdialogs.h"

#include "core/document.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace {

// OK et Annuler à droite, avec les boutons de Photoshop placés dessous
QVBoxLayout* buttonColumn(QDialog& dlg, QHBoxLayout* root)
{
    auto* col = new QVBoxLayout;
    auto* ok = new QPushButton(QObject::tr("OK"));
    ok->setDefault(true);
    ok->setObjectName(QStringLiteral("ok"));
    auto* cancel = new QPushButton(QObject::tr("Annuler"));
    QObject::connect(ok, &QPushButton::clicked, &dlg, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    col->addWidget(ok);
    col->addWidget(cancel);
    root->addLayout(col);
    return col;
}

QPushButton* greyed(const QString& text)
{
    auto* b = new QPushButton(text);
    b->setEnabled(false);
    return b;
}

// Les deux boîtes réservent les deux premières places à Par défaut et Personnalisé.
// On garde les noms dans les valeurs, car une barre oblique délimite les groupes de QSettings.
constexpr int kCustom = 1, kFirstSaved = 2;

void presetControls(QDialog& dlg, QVBoxLayout* column, QComboBox* preset, const QString& key,
                    std::function<QVariantMap()> values, std::function<bool(const QVariantMap&)> valid,
                    std::function<void(const QVariantMap&)> apply)
{
    auto* save = new QPushButton(QObject::tr("Enregistrer le paramètre prédéfini..."));
    save->setObjectName(QStringLiteral("analysisSavePreset"));
    auto* remove = new QPushButton(QObject::tr("Supprimer le paramètre prédéfini"));
    remove->setObjectName(QStringLiteral("analysisDeletePreset"));
    column->addWidget(save);
    column->addWidget(remove);
    column->addStretch(1);
    const auto current = values();
    for (const auto& entry : QSettings().value(key).toList()) {
        auto data = entry.toMap();
        const auto name = data.take(QStringLiteral("name")).toString().trimmed();
        if (name.isEmpty() || preset->findText(name) >= 0 || !valid(data)) continue;
        preset->addItem(name, data);
        if (data == current && preset->currentIndex() == kCustom) preset->setCurrentIndex(preset->count() - 1);
    }
    const auto persist = [preset, key] {
        QVariantList entries;
        for (int i = kFirstSaved; i < preset->count(); ++i) {
            auto data = preset->itemData(i).toMap();
            data.insert(QStringLiteral("name"), preset->itemText(i));
            entries.append(data);
        }
        QSettings().setValue(key, entries);
    };
    remove->setEnabled(preset->currentIndex() >= kFirstSaved);
    QObject::connect(preset, &QComboBox::currentIndexChanged, &dlg, [preset, remove, apply](int index) {
        remove->setEnabled(index >= kFirstSaved);
        if (index != kCustom && index >= 0) apply(preset->itemData(index).toMap());
    });
    QObject::connect(save, &QPushButton::clicked, &dlg, [=, &dlg] {
        const auto data = values();
        if (!valid(data)) {
            QMessageBox::warning(&dlg, dlg.windowTitle(), QObject::tr("Indiquez des unités logiques."));
            return;
        }
        const auto initial = preset->currentIndex() >= kFirstSaved ? preset->currentText() : QString();
        const auto name = QInputDialog::getText(&dlg, save->text(), QObject::tr("Nom :"), QLineEdit::Normal, initial).trimmed();
        if (name.isEmpty()) return;
        int index = preset->findText(name);
        if (index < 0) {
            index = preset->count();
            preset->addItem(name, data);
        } else if (index < kFirstSaved) {
            QMessageBox::warning(&dlg, save->text(), QObject::tr("Ce nom est réservé. Choisissez un autre nom."));
            return;
        } else {
            if (QMessageBox::question(&dlg, save->text(), QObject::tr("Remplacer le paramètre prédéfini « %1 » ?").arg(name),
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
            preset->setItemData(index, data);
        }
        preset->setCurrentIndex(index);
        persist();
    });
    QObject::connect(remove, &QPushButton::clicked, &dlg, [=, &dlg] {
        const int index = preset->currentIndex();
        if (index < kFirstSaved) return;
        if (QMessageBox::question(&dlg, remove->text(), QObject::tr("Supprimer le paramètre prédéfini « %1 » ?").arg(preset->currentText()),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        preset->setCurrentIndex(kCustom);
        preset->removeItem(index);
        persist();
    });
}

} // namespace

std::optional<img::MeasurementScale> askMeasurementScale(QWidget* parent, const img::MeasurementScale& current)
{
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("measurementScaleDialog"));
    dlg.setWindowTitle(QObject::tr("Échelle de mesure"));
    auto* root = new QHBoxLayout(&dlg);
    auto* form = new QFormLayout;
    root->addLayout(form, 1);
    auto* preset = new QComboBox;
    preset->addItems({QObject::tr("Par défaut"), QObject::tr("Personnalisé")});
    preset->setCurrentIndex(current.isDefault() ? 0 : 1);
    preset->setObjectName(QStringLiteral("measurementScalePreset"));
    form->addRow(QObject::tr("Paramètres prédéfinis :"), preset);
    auto* pixels = new QDoubleSpinBox;
    pixels->setObjectName(QStringLiteral("measurementScalePixels"));
    pixels->setDecimals(4);
    pixels->setRange(0.0001, 1e9);
    pixels->setValue(current.pixelLength);
    form->addRow(QObject::tr("Longueur en pixels :"), pixels);
    auto* logical = new QDoubleSpinBox;
    logical->setObjectName(QStringLiteral("measurementScaleLogical"));
    logical->setDecimals(4);
    logical->setRange(0.0001, 1e9);
    logical->setValue(current.logicalLength);
    form->addRow(QObject::tr("Longueur logique :"), logical);
    auto* units = new QLineEdit(QString::fromStdString(current.units));
    units->setObjectName(QStringLiteral("measurementScaleUnits"));
    form->addRow(QObject::tr("Unités logiques :"), units);
    auto* ratio = new QLabel;
    form->addRow(ratio);
    const auto update = [&] {
        ratio->setText(QObject::tr("%1 px = %2 %3")
                           .arg(QLocale().toString(pixels->value(), 'g', 6), QLocale().toString(logical->value(), 'f', 4), units->text()));
    };
    update();
    const auto edited = [&] {
        preset->setCurrentIndex(kCustom);
        update();
    };
    QObject::connect(pixels, &QDoubleSpinBox::valueChanged, &dlg, edited);
    QObject::connect(logical, &QDoubleSpinBox::valueChanged, &dlg, edited);
    QObject::connect(units, &QLineEdit::textChanged, &dlg, edited);
    const auto values = [=] {
        return QVariantMap{{QStringLiteral("pixels"), pixels->value()}, {QStringLiteral("logical"), logical->value()},
                           {QStringLiteral("units"), units->text().trimmed()}};
    };
    const auto valid = [](const QVariantMap& data) {
        const auto length = [](double n) { return n >= 0.0001 && n <= 1e9; };
        return length(data.value(QStringLiteral("pixels")).toDouble()) && length(data.value(QStringLiteral("logical")).toDouble()) &&
               !data.value(QStringLiteral("units")).toString().trimmed().isEmpty();
    };
    const auto apply = [&](const QVariantMap& data) {
        const QSignalBlocker p(pixels), l(logical), u(units);
        pixels->setValue(data.value(QStringLiteral("pixels"), 1.).toDouble());
        logical->setValue(data.value(QStringLiteral("logical"), 1.).toDouble());
        units->setText(data.value(QStringLiteral("units"), QStringLiteral("pixels")).toString());
        update();
    };
    auto* col = buttonColumn(dlg, root);
    col->addWidget(greyed(QObject::tr("Charger...")));
    presetControls(dlg, col, preset, QStringLiteral("analysis/scalePresets"), values, valid, apply);
    while (dlg.exec() == QDialog::Accepted) {
        if (units->text().trimmed().isEmpty()) {
            QMessageBox::warning(&dlg, QObject::tr("Échelle de mesure"), QObject::tr("Indiquez des unités logiques."));
            continue;
        }
        return img::MeasurementScale{pixels->value(), logical->value(), units->text().trimmed().toStdString()};
    }
    return std::nullopt;
}

bool askDataPoints(QWidget* parent, std::array<bool, img::kDataPointCount>& points)
{
    using img::DataPoint;
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("dataPointsDialog"));
    dlg.setWindowTitle(QObject::tr("Sélectionner des points de données"));
    auto* root = new QHBoxLayout(&dlg);
    auto* left = new QVBoxLayout;
    root->addLayout(left, 1);
    auto* presetRow = new QHBoxLayout;
    presetRow->addWidget(new QLabel(QObject::tr("Paramètre prédéfini du point de données :")));
    auto* preset = new QComboBox;
    preset->setObjectName(QStringLiteral("dataPointsPreset"));
    preset->addItems({QObject::tr("Par défaut"), QObject::tr("Personnalisé")});
    preset->setCurrentIndex(std::all_of(points.begin(), points.end(), [](bool on) { return on; }) ? 0 : kCustom);
    presetRow->addWidget(preset, 1);
    left->addLayout(presetRow);
    // Quatre groupes, comme dans Photoshop ; « Nombre » est partagé par les trois sources
    std::array<bool, img::kDataPointCount> next = points;
    std::vector<std::pair<DataPoint, QCheckBox*>> boxes;
    const auto group = [&](const QString& title, std::initializer_list<DataPoint> ps, QGridLayout* grid, int row, int col) {
        auto* g = new QGroupBox(title);
        auto* v = new QVBoxLayout(g);
        for (DataPoint p : ps) {
            auto* b = new QCheckBox(QString::fromStdString(img::dataPointName(p)));
            b->setObjectName(QStringLiteral("dataPoint_") + QLatin1String(img::dataPointKey(p)));
            b->setChecked(next[static_cast<size_t>(p)]);
            v->addWidget(b);
            boxes.emplace_back(p, b);
        }
        v->addStretch(1);
        grid->addWidget(g, row, col, ps.size() > 8 ? 2 : 1, 1);
    };
    auto* grid = new QGridLayout;
    group(QObject::tr("Commun"),
          {DataPoint::Label, DataPoint::DateTime, DataPoint::Document, DataPoint::Source, DataPoint::Scale, DataPoint::ScaleUnits, DataPoint::ScaleFactor},
          grid, 0, 0);
    group(QObject::tr("Sélections"),
          {DataPoint::Count, DataPoint::Area, DataPoint::Perimeter, DataPoint::Circularity, DataPoint::Height, DataPoint::Width, DataPoint::GrayMin,
           DataPoint::GrayMax, DataPoint::GrayMean, DataPoint::GrayMedian, DataPoint::IntegratedDensity, DataPoint::Histogram},
          grid, 0, 1);
    auto* right = new QVBoxLayout;
    grid->addLayout(right, 1, 0);
    {
        auto* inner = new QGridLayout;
        group(QObject::tr("Outil Règle"), {DataPoint::Count, DataPoint::Length, DataPoint::Angle}, inner, 0, 0);
        group(QObject::tr("Outil Compteur"), {DataPoint::Count}, inner, 1, 0);
        right->addLayout(inner);
    }
    left->addLayout(grid);
    // Les cases d'un même point restent d'accord
    for (auto& [p, b] : boxes)
        QObject::connect(b, &QCheckBox::toggled, &dlg, [&boxes, p, &next, preset](bool on) {
            preset->setCurrentIndex(kCustom);
            next[static_cast<size_t>(p)] = on;
            for (auto& [q, c] : boxes)
                if (q == p && c->isChecked() != on) {
                    const QSignalBlocker block(c);
                    c->setChecked(on);
                }
        });
    const auto values = [&next] {
        QStringList keys;
        for (int k = 0; k < img::kDataPointCount; ++k)
            if (next[size_t(k)]) keys.append(QLatin1String(img::dataPointKey(static_cast<DataPoint>(k))));
        return QVariantMap{{QStringLiteral("points"), keys}};
    };
    const auto valid = [](const QVariantMap& data) {
        return data.value(QStringLiteral("points")).metaType().id() == QMetaType::QStringList;
    };
    const auto apply = [&](const QVariantMap& data) {
        const QStringList keys = data.value(QStringLiteral("points")).toStringList();
        for (auto& [p, box] : boxes) {
            const QSignalBlocker blocked(box);
            next[size_t(p)] = data.isEmpty() || keys.contains(QLatin1String(img::dataPointKey(p)));
            box->setChecked(next[size_t(p)]);
        }
    };
    presetControls(dlg, buttonColumn(dlg, root), preset, QStringLiteral("analysis/pointPresets"), values, valid, apply);
    if (dlg.exec() != QDialog::Accepted) return false;
    points = next;
    return true;
}

std::optional<ScaleMarkerOptions> askScaleMarker(QWidget* parent, const img::Document& doc, ScaleMarkerOptions start)
{
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("scaleMarkerDialog"));
    dlg.setWindowTitle(QObject::tr("Marqueur d'échelle de mesure"));
    auto* root = new QHBoxLayout(&dlg);
    auto* left = new QVBoxLayout;
    root->addLayout(left, 1);
    auto* form = new QFormLayout;
    left->addLayout(form);
    auto* lengthRow = new QHBoxLayout;
    auto* length = new QDoubleSpinBox;
    length->setObjectName(QStringLiteral("scaleMarkerLength"));
    length->setDecimals(4);
    length->setRange(0.0001, 1e9);
    length->setValue(start.length > 0 ? start.length : img::niceScaleLength(doc));
    lengthRow->addWidget(length, 1);
    lengthRow->addWidget(new QLabel(QString::fromStdString(doc.scale.units)));
    form->addRow(QObject::tr("Longueur :"), lengthRow);
    auto* font = new QFontComboBox;
    font->setObjectName(QStringLiteral("scaleMarkerFont"));
    if (!start.family.isEmpty()) font->setCurrentFont(QFont(start.family));
    form->addRow(QObject::tr("Police :"), font);
    auto* size = new QDoubleSpinBox;
    size->setObjectName(QStringLiteral("scaleMarkerSize"));
    size->setRange(1, 1000);
    size->setSuffix(QObject::tr(" pt"));
    size->setValue(start.fontSize);
    form->addRow(QObject::tr("Taille de la police :"), size);
    auto* text = new QCheckBox(QObject::tr("Afficher le texte"));
    text->setObjectName(QStringLiteral("scaleMarkerShowText"));
    text->setChecked(start.showText);
    form->addRow(text);
    auto* position = new QComboBox;
    position->setObjectName(QStringLiteral("scaleMarkerPosition"));
    position->addItems({QObject::tr("Bas"), QObject::tr("Haut")});
    position->setCurrentIndex(start.textTop ? 1 : 0);
    form->addRow(QObject::tr("Position du texte :"), position);
    auto* color = new QComboBox;
    color->setObjectName(QStringLiteral("scaleMarkerColor"));
    color->addItems({QObject::tr("Noir"), QObject::tr("Blanc")});
    color->setCurrentIndex(start.white ? 1 : 0);
    form->addRow(QObject::tr("Couleur :"), color);
    QObject::connect(text, &QCheckBox::toggled, position, &QWidget::setEnabled);
    position->setEnabled(text->isChecked());
    buttonColumn(dlg, root)->addStretch(1);
    while (dlg.exec() == QDialog::Accepted) {
        ScaleMarkerOptions o{length->value(), font->currentFont().family(), size->value(), text->isChecked(), position->currentIndex() == 1,
                             color->currentIndex() == 1};
        const double fontPx = o.fontSize * doc.resolution / 72;
        if (!img::scaleBarRect(doc, o.length, fontPx, o.showText, o.textTop)) {
            QMessageBox::warning(&dlg, QObject::tr("Marqueur d'échelle de mesure"),
                                 doc.height() < 8 ? QObject::tr("L'image est trop petite pour un marqueur d'échelle (8 pixels de haut au moins).")
                                                  : QObject::tr("Le marqueur d'échelle doit tenir dans la largeur de l'image (entre 1 et %1 pixels).").arg(doc.width()));
            continue;
        }
        return o;
    }
    return std::nullopt;
}
