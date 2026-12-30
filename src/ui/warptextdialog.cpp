#include "warptextdialog.h"

#include "adjustdialogs.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include <array>

bool askWarpText(QWidget* parent, img::TextContent& t, const std::function<void(const img::TextContent&)>& preview)
{
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("warpTextDialog"));
    dlg.setWindowTitle(QObject::tr("Déformer le texte"));
    auto* root = new QHBoxLayout(&dlg);
    auto* left = new QVBoxLayout;
    root->addLayout(left, 1);

    // Style, dans l'ordre de Photoshop (numéros de WarpStyle)
    auto* styleRow = new QHBoxLayout;
    styleRow->addWidget(new QLabel(QObject::tr("Style :")));
    auto* style = new QComboBox;
    style->setObjectName(QStringLiteral("warpTextStyle"));
    style->addItem(QObject::tr("Aucun"), 0);
    const char* names[15] = {QT_TRANSLATE_NOOP("QObject", "Arc"),           QT_TRANSLATE_NOOP("QObject", "Arc inférieur"),       QT_TRANSLATE_NOOP("QObject", "Arc supérieur"), QT_TRANSLATE_NOOP("QObject", "Arche"),
                             QT_TRANSLATE_NOOP("QObject", "Renflement"),    QT_TRANSLATE_NOOP("QObject", "Coquille inférieure"), QT_TRANSLATE_NOOP("QObject", "Coquille supérieure"),
                             QT_TRANSLATE_NOOP("QObject", "Drapeau"),       QT_TRANSLATE_NOOP("QObject", "Onde"),                QT_TRANSLATE_NOOP("QObject", "Poisson"),      QT_TRANSLATE_NOOP("QObject", "Montée"),
                             QT_TRANSLATE_NOOP("QObject", "Œil de poisson"), QT_TRANSLATE_NOOP("QObject", "Gonflement"),         QT_TRANSLATE_NOOP("QObject", "Compression"),  QT_TRANSLATE_NOOP("QObject", "Torsion")};
    // Une icône par style, en groupes séparés comme dans la barre de Déformation (PhotoCraft #3656)
    for (int k = 0; k < 15; ++k) {
        if (k == 0 || k == 3 || k == 7 || k == 11) style->insertSeparator(style->count());
        style->addItem(warpIcon(static_cast<img::WarpStyle>(k + 2)), QObject::tr(names[k]), k + 2);
    }
    // Un Cylindre vient d'un PSD ou de Transformation › Déformation : la boîte le garde, elle n'en fait pas (PhotoCraft #28577)
    if (t.cylindrical()) {
        style->insertSeparator(style->count());
        style->addItem(warpIcon(img::WarpStyle::Cylinder), QObject::tr("Cylindre"), int(img::TextContent::kCylinder));
    }
    style->setCurrentIndex(std::max(0, style->findData(int(t.warped() ? t.warpStyle : 0))));
    styleRow->addWidget(style, 1);
    left->addLayout(styleRow);

    auto* orientation = new QHBoxLayout;
    auto* horizontal = new QRadioButton(QObject::tr("Horizontal"));
    auto* vertical = new QRadioButton(QObject::tr("Vertical"));
    horizontal->setObjectName(QStringLiteral("warpTextHorizontal"));
    vertical->setObjectName(QStringLiteral("warpTextVertical"));
    (t.warpVertical ? vertical : horizontal)->setChecked(true);
    orientation->addSpacing(40);
    orientation->addWidget(horizontal);
    orientation->addWidget(vertical);
    orientation->addStretch();
    left->addLayout(orientation);

    // Inflexion, Distorsion horizontale, Distorsion verticale : curseur et champ, -100 … 100 %
    auto* grid = new QGridLayout;
    WholeFilterField* fields[3] = {};
    QSlider* sliders[3] = {};
    QLabel* labels[3] = {};
    const QString titles[3] = {QObject::tr("Inflexion :"), QObject::tr("Distorsion horizontale :"), QObject::tr("Distorsion verticale :")};
    const float values[3] = {t.warpBend, t.warpHDistort, t.warpVDistort};
    const char* objectNames[3] = {"warpTextBend", "warpTextHDistort", "warpTextVDistort"};
    for (int k = 0; k < 3; ++k) {
        labels[k] = new QLabel(titles[k]);
        fields[k] = new WholeFilterField;
        fields[k]->setObjectName(QLatin1String(objectNames[k]));
        fields[k]->setRange(-100, 100);
        fields[k]->setSuffix(QStringLiteral(" %"));
        fields[k]->setProperty("rangeAlert", dlg.windowTitle());
        fields[k]->setProperty("rangeUnit", QStringLiteral(" %"));
        fields[k]->setProperty("emptyAlert", true);
        fields[k]->setValue(static_cast<int>(std::lround(values[k])));
        sliders[k] = new QSlider(Qt::Horizontal);
        sliders[k]->setRange(-100, 100);
        sliders[k]->setValue(fields[k]->value());
        QObject::connect(sliders[k], &QSlider::valueChanged, fields[k], &QSpinBox::setValue);
        QObject::connect(fields[k], &QSpinBox::valueChanged, sliders[k], &QSlider::setValue);
        grid->addWidget(labels[k], 2 * k, 0);
        grid->addWidget(fields[k], 2 * k, 1, Qt::AlignRight);
        grid->addWidget(sliders[k], 2 * k + 1, 0, 1, 2);
    }
    left->addLayout(grid);
    left->addStretch();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Qt::Vertical);
    buttons->button(QDialogButtonBox::Cancel)->setText(QObject::tr("Annuler"));
    // OK sur un champ vidé : l'alerte, la valeur d'avant, et la boîte reste ouverte (PhotoCraft #32429). OK ne prend pas le
    // clavier au clic, sinon le champ qu'il quitte serait déjà rempli
    buttons->button(QDialogButtonBox::Ok)->setFocusPolicy(Qt::TabFocus);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        if (!fields[0]->isEnabled() || std::ranges::none_of(fields, &WholeFilterField::refusesEmpty)) dlg.accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    root->addWidget(buttons, 0, Qt::AlignTop);

    img::TextContent work = t;
    const auto update = [&] {
        const int chosen = style->currentData().toInt();
        const bool kept = chosen == img::TextContent::kCylinder, on = chosen != 0 && !kept;
        // Avec « Aucun », le reste est grisé et les champs sont vides, comme dans Photoshop (PhotoCraft #32425)
        for (QWidget* w : std::initializer_list<QWidget*>{horizontal, vertical}) w->setEnabled(on);
        for (int k = 0; k < 3; ++k) {
            labels[k]->setEnabled(on);
            fields[k]->showValue(on);
            fields[k]->setEnabled(on);
            sliders[k]->setEnabled(on);
        }
        if (kept) {
            work = t;
            if (preview) preview(work);
            return;
        }
        work.cylinder.reset();
        work.warpStyle = static_cast<uint8_t>(chosen);
        work.warpVertical = vertical->isChecked();
        work.warpBend = static_cast<float>(fields[0]->value());
        work.warpHDistort = static_cast<float>(fields[1]->value());
        work.warpVDistort = static_cast<float>(fields[2]->value());
        if (preview) preview(work);
    };
    // « Aucun » remet les autres valeurs au départ : le style suivant en repart ; d'un style à l'autre, elles restent (PhotoCraft #32426)
    QObject::connect(style, &QComboBox::currentIndexChanged, &dlg, [&] {
        if (style->currentData().toInt() == 0) {
            const std::array<QSignalBlocker, 5> quiet{QSignalBlocker(horizontal), QSignalBlocker(vertical), QSignalBlocker(fields[0]), QSignalBlocker(fields[1]), QSignalBlocker(fields[2])};
            horizontal->setChecked(true);
            for (int k = 0; k < 3; ++k) {
                fields[k]->setValue(k == 0 ? 50 : 0);
                sliders[k]->setValue(fields[k]->value());
            }
        }
        update();
    });
    QObject::connect(vertical, &QRadioButton::toggled, &dlg, update);
    for (QSpinBox* f : fields) QObject::connect(f, &QSpinBox::valueChanged, &dlg, update);
    update();
    if (dlg.exec() != QDialog::Accepted) return false;
    t = work;
    return true;
}
