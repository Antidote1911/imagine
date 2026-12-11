#include "colorrangedialog.h"

#include "core/adjust.h"
#include "icons.h"
#include "imagepick.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QGuiApplication>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace {

// L'aperçu cliquable : un clic y prend une couleur avec la pipette choisie
class RangePreview : public QLabel {
public:
    std::function<void(QPoint, Qt::KeyboardModifiers)> picked;
protected:
    void mousePressEvent(QMouseEvent* e) override
    {
        if (picked) picked(e->position().toPoint(), e->modifiers());
    }
};

std::array<float, 3> labOf(const QColor& c)
{
    const float rgb[3] = {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())};
    return img::srgbToLab(rgb);
}

// Derniers réglages : Photoshop les garde d'une ouverture à l'autre
struct Last {
    int select = 0;
    int fuzziness = 40;
    bool localized = false;
    int rangePercent = 100;
    bool invert = false;
    bool showImage = false;
};
Last last;

} // namespace

std::optional<img::ColorRangeOptions> askColorRange(QWidget* parent, const QImage& composite, const QColor& first)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("Plage de couleurs"));
    auto* root = new QHBoxLayout(&dlg);
    auto* left = new QVBoxLayout;
    root->addLayout(left, 1);
    auto* form = new QFormLayout;
    left->addLayout(form);
    auto* select = new QComboBox;
    select->setObjectName(QStringLiteral("rangeSelect"));
    select->addItem(icons::get(QStringLiteral("pipette")), QObject::tr("Couleurs échantillonnées"));
    select->insertSeparator(select->count());
    for (const QString& n : {QObject::tr("Rouges"), QObject::tr("Jaunes"), QObject::tr("Verts"), QObject::tr("Cyans"), QObject::tr("Bleus"), QObject::tr("Magentas")})
        select->addItem(n);
    select->insertSeparator(select->count());
    for (const QString& n : {QObject::tr("Tons clairs"), QObject::tr("Tons moyens"), QObject::tr("Tons foncés")}) select->addItem(n);
    select->insertSeparator(select->count());
    select->addItem(QObject::tr("Tons chair"));
    select->insertSeparator(select->count());
    select->addItem(QObject::tr("Couleurs non imprimables"));
    if (auto* model = qobject_cast<QStandardItemModel*>(select->model())) model->item(select->count() - 1)->setEnabled(false); // pas de gestion des couleurs
    // Index du menu → RangeSelect (les séparateurs sont des entrées de la liste)
    const auto kindAt = [select](int index) {
        const QString t = select->itemText(index);
        const QStringList names{QObject::tr("Couleurs échantillonnées"), QObject::tr("Rouges"), QObject::tr("Jaunes"), QObject::tr("Verts"), QObject::tr("Cyans"),
                                QObject::tr("Bleus"), QObject::tr("Magentas"), QObject::tr("Tons clairs"), QObject::tr("Tons moyens"), QObject::tr("Tons foncés"),
                                QObject::tr("Tons chair")};
        return static_cast<img::RangeSelect>(std::max(0, static_cast<int>(names.indexOf(t))));
    };
    const auto indexOf = [select](img::RangeSelect k) {
        const QStringList names{QObject::tr("Couleurs échantillonnées"), QObject::tr("Rouges"), QObject::tr("Jaunes"), QObject::tr("Verts"), QObject::tr("Cyans"),
                                QObject::tr("Bleus"), QObject::tr("Magentas"), QObject::tr("Tons clairs"), QObject::tr("Tons moyens"), QObject::tr("Tons foncés"),
                                QObject::tr("Tons chair")};
        return select->findText(names[static_cast<int>(k)]);
    };
    select->setCurrentIndex(indexOf(static_cast<img::RangeSelect>(last.select)));
    form->addRow(QObject::tr("Sélection :"), select);
    auto* faces = new QCheckBox(QObject::tr("Détecter les visages"));
    faces->setEnabled(false); // pas encore fait
    auto* localized = new QCheckBox(QObject::tr("Groupes de couleurs localisés"));
    localized->setObjectName(QStringLiteral("rangeLocalized"));
    localized->setChecked(last.localized);
    form->addRow(QString(), faces);
    form->addRow(QString(), localized);
    const auto sliderRow = [&](const QString& name, int lo, int hi, int value, const QString& suffix) {
        auto* row = new QHBoxLayout;
        auto* slider = new QSlider(Qt::Horizontal);
        slider->setRange(lo, hi);
        slider->setValue(value);
        auto* box = new QSpinBox;
        box->setRange(lo, hi);
        box->setValue(value);
        box->setSuffix(suffix);
        QObject::connect(slider, &QSlider::valueChanged, box, &QSpinBox::setValue);
        QObject::connect(box, &QSpinBox::valueChanged, slider, &QSlider::setValue);
        row->addWidget(slider, 1);
        row->addWidget(box);
        form->addRow(name, row);
        return box;
    };
    QSpinBox* fuzziness = sliderRow(QObject::tr("Tolérance :"), 0, 200, last.fuzziness, QString());
    fuzziness->setObjectName(QStringLiteral("rangeFuzziness"));
    QSpinBox* range = sliderRow(QObject::tr("Plage :"), 0, 100, last.rangePercent, QStringLiteral(" %"));
    // L'aperçu, Sélection ou Image
    auto* preview = new RangePreview;
    preview->setObjectName(QStringLiteral("rangePreview"));
    preview->setAlignment(Qt::AlignCenter);
    preview->setMinimumSize(220, 220);
    preview->setStyleSheet(QStringLiteral("background: #202020;"));
    left->addWidget(preview, 1);
    auto* viewRow = new QHBoxLayout;
    auto* showSelection = new QRadioButton(QObject::tr("Sélection"));
    auto* showImage = new QRadioButton(QObject::tr("Image"));
    (last.showImage ? showImage : showSelection)->setChecked(true);
    viewRow->addStretch();
    viewRow->addWidget(showSelection);
    viewRow->addWidget(showImage);
    viewRow->addStretch();
    left->addLayout(viewRow);
    auto* previewMode = new QComboBox;
    previewMode->addItems({QObject::tr("Sans"), QObject::tr("Niveaux de gris"), QObject::tr("Cache noir"), QObject::tr("Cache blanc"), QObject::tr("Masque")});
    previewMode->setEnabled(false); // pas encore fait : l'aperçu reste dans la boîte
    auto* modeForm = new QFormLayout;
    modeForm->addRow(QObject::tr("Aperçu de la sélection :"), previewMode);
    left->addLayout(modeForm);
    // À droite : OK, Annuler, Charger, Enregistrer, pipettes, Inverser
    auto* right = new QVBoxLayout;
    root->addLayout(right);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Qt::Vertical);
    right->addWidget(buttons);
    for (const QString& n : {QObject::tr("Charger…"), QObject::tr("Enregistrer…")}) {
        auto* b = new QPushButton(n);
        b->setEnabled(false); // pas encore fait
        right->addWidget(b);
    }
    auto* pickers = new QHBoxLayout;
    auto* group = new QButtonGroup(&dlg);
    QToolButton* tools[3];
    const char* iconNames[3] = {"pipette", "plus", "minus"};
    const QString tips[3] = {QObject::tr("Pipette"), QObject::tr("Ajouter à l'échantillon"), QObject::tr("Soustraire de l'échantillon")};
    for (int k = 0; k < 3; ++k) {
        tools[k] = new QToolButton;
        tools[k]->setIcon(icons::get(QLatin1String(iconNames[k])));
        tools[k]->setToolTip(tips[k]);
        tools[k]->setCheckable(true);
        tools[k]->setObjectName(QStringLiteral("rangePick%1").arg(k));
        group->addButton(tools[k], k);
        pickers->addWidget(tools[k]);
    }
    tools[0]->setChecked(true);
    right->addLayout(pickers);
    auto* invert = new QCheckBox(QObject::tr("Inverser"));
    invert->setObjectName(QStringLiteral("rangeInvert"));
    invert->setChecked(last.invert);
    right->addWidget(invert);
    right->addStretch();
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    // L'image réduite, sur laquelle l'aperçu se calcule
    const QImage small = composite.scaled(QSize(220, 220), Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    const double scale = composite.width() > 0 ? static_cast<double>(composite.width()) / small.width() : 1;
    img::ColorRangeOptions o;
    o.range = img::LabRange::point(labOf(first));
    const auto options = [&] {
        img::ColorRangeOptions r = o;
        r.select = kindAt(select->currentIndex());
        r.fuzziness = static_cast<float>(fuzziness->value());
        r.invert = invert->isChecked();
        if (localized->isChecked() && r.select == img::RangeSelect::Sampled && !r.at.empty())
            r.localized = static_cast<float>(range->value()) / 100.0f * std::max(composite.width(), composite.height());
        return r;
    };
    const auto refresh = [&] {
        const bool sampled = kindAt(select->currentIndex()) == img::RangeSelect::Sampled;
        localized->setEnabled(sampled);
        range->setEnabled(sampled && localized->isChecked());
        for (QToolButton* t : tools) t->setEnabled(sampled);
        fuzziness->setEnabled(sampled || select->currentIndex() >= indexOf(img::RangeSelect::Highlights));
        if (showImage->isChecked()) {
            preview->setPixmap(QPixmap::fromImage(small));
            return;
        }
        img::ColorRangeOptions r = options();
        // Sur l'image réduite, les positions des échantillons et le rayon suivent l'échelle
        for (auto& a : r.at) a = {static_cast<float>(a[0] / scale), static_cast<float>(a[1] / scale)};
        if (r.localized) r.localized = *r.localized / static_cast<float>(scale);
        const std::vector<uint8_t> cover = img::colorRange(small.constBits(), small.width(), small.height(), small.bytesPerLine(), r);
        QImage gray(small.width(), small.height(), QImage::Format_Grayscale8);
        for (int y = 0; y < gray.height(); ++y)
            std::copy_n(cover.data() + static_cast<size_t>(y) * static_cast<size_t>(small.width()), small.width(), gray.scanLine(y));
        preview->setPixmap(QPixmap::fromImage(gray));
    };
    // Un prélèvement au pixel (dx, dy) du document, avec l'outil choisi ou les touches
    const auto pickDoc = [&](int dx, int dy, Qt::KeyboardModifiers mods) {
        if (kindAt(select->currentIndex()) != img::RangeSelect::Sampled || composite.isNull()) return;
        if (dx < 0 || dy < 0 || dx >= composite.width() || dy >= composite.height()) return;
        const QColor c = composite.pixelColor(dx, dy).toRgb();
        const auto lab = labOf(c);
        // Maj ajoute, Alt soustrait, comme les pipettes de Photoshop
        int tool = group->checkedId();
        if (mods & Qt::ShiftModifier) tool = 1;
        if (mods & Qt::AltModifier) tool = 2;
        if (tool == 0) {
            o.range = img::LabRange::point(lab);
            o.at = {{static_cast<float>(dx), static_cast<float>(dy)}};
        } else if (tool == 1) {
            o.range = o.range.grow(lab);
            o.at.push_back({static_cast<float>(dx), static_cast<float>(dy)});
        } else {
            o.range = o.range.subtract(lab, static_cast<float>(fuzziness->value()));
        }
        refresh();
    };
    preview->picked = [&](QPoint at, Qt::KeyboardModifiers mods) {
        if (small.isNull()) return;
        // Position dans l'image réduite (centrée dans l'aperçu), puis dans le document
        const QPoint origin((preview->width() - small.width()) / 2, (preview->height() - small.height()) / 2);
        const QPoint p = at - origin;
        if (!QRect(QPoint(0, 0), small.size()).contains(p)) return;
        pickDoc(std::clamp(static_cast<int>(p.x() * scale), 0, composite.width() - 1), std::clamp(static_cast<int>(p.y() * scale), 0, composite.height() - 1),
                mods);
    };
    // Comme Photoshop, les pipettes prennent aussi sur l'image : un clic sur un bouton de pipette arme la prise
    for (QToolButton* t : tools)
        QObject::connect(t, &QToolButton::clicked, &dlg, [&] {
            imagepick::start(
                &dlg, [&](QPoint at) { pickDoc(at.x(), at.y(), QGuiApplication::keyboardModifiers()); }, [] {});
        });
    QObject::connect(select, &QComboBox::currentIndexChanged, &dlg, refresh);
    QObject::connect(fuzziness, &QSpinBox::valueChanged, &dlg, refresh);
    QObject::connect(range, &QSpinBox::valueChanged, &dlg, refresh);
    for (QCheckBox* c : {localized, invert}) QObject::connect(c, &QCheckBox::toggled, &dlg, refresh);
    QObject::connect(showImage, &QRadioButton::toggled, &dlg, refresh);
    refresh();
    const bool accepted = dlg.exec() == QDialog::Accepted;
    imagepick::stop();
    if (!accepted) return std::nullopt;
    last.select = static_cast<int>(kindAt(select->currentIndex()));
    last.fuzziness = fuzziness->value();
    last.localized = localized->isChecked();
    last.rangePercent = range->value();
    last.invert = invert->isChecked();
    last.showImage = showImage->isChecked();
    return options();
}
