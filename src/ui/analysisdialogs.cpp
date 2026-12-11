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
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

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
    pixels->setRange(0.0001, 1e9);
    pixels->setDecimals(4);
    pixels->setValue(current.pixelLength);
    form->addRow(QObject::tr("Longueur en pixels :"), pixels);
    auto* logical = new QDoubleSpinBox;
    logical->setObjectName(QStringLiteral("measurementScaleLogical"));
    logical->setRange(0.0001, 1e9);
    logical->setDecimals(4);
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
    // Choisir « Par défaut » remet 1 pixel = 1 pixel ; toucher une valeur passe en « Personnalisé »
    bool setting = false;
    QObject::connect(preset, &QComboBox::currentIndexChanged, &dlg, [&](int i) {
        if (i != 0) return;
        setting = true;
        pixels->setValue(1);
        logical->setValue(1);
        units->setText(QStringLiteral("pixels"));
        setting = false;
        update();
    });
    const auto edited = [&] {
        if (!setting) preset->setCurrentIndex(1);
        update();
    };
    QObject::connect(pixels, &QDoubleSpinBox::valueChanged, &dlg, edited);
    QObject::connect(logical, &QDoubleSpinBox::valueChanged, &dlg, edited);
    QObject::connect(units, &QLineEdit::textEdited, &dlg, edited);
    QVBoxLayout* col = buttonColumn(dlg, root);
    col->addWidget(greyed(QObject::tr("Charger...")));
    col->addWidget(greyed(QObject::tr("Enregistrer le paramètre prédéfini...")));
    col->addWidget(greyed(QObject::tr("Supprimer le paramètre prédéfini")));
    col->addStretch(1);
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
    preset->addItem(QObject::tr("Personnalisé"));
    preset->setEnabled(false);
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
        group(QObject::tr("Outil Comptage"), {DataPoint::Count}, inner, 1, 0);
        right->addLayout(inner);
    }
    left->addLayout(grid);
    // Les cases d'un même point restent d'accord
    for (auto& [p, b] : boxes)
        QObject::connect(b, &QCheckBox::toggled, &dlg, [&boxes, p, &next](bool on) {
            next[static_cast<size_t>(p)] = on;
            for (auto& [q, c] : boxes)
                if (q == p && c->isChecked() != on) {
                    const QSignalBlocker block(c);
                    c->setChecked(on);
                }
        });
    QVBoxLayout* col = buttonColumn(dlg, root);
    col->addWidget(greyed(QObject::tr("Enregistrer le paramètre prédéfini...")));
    col->addWidget(greyed(QObject::tr("Supprimer le paramètre prédéfini")));
    col->addStretch(1);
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
    length->setRange(0.0001, 1e9);
    length->setDecimals(4);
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
