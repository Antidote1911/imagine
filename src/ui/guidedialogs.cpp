#include "guidedialogs.h"
#include "colorpicker.h"
#include "unitspin.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QRadioButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <array>

namespace {

// Des pixels, montrés dans l'unité des règles ; une longueur se tape aussi avec son unité, ou en % de ce côté de l'image
// (PhotoCraft #6082, #8719)
QDoubleSpinBox* pixels(double value, const char* name, const GuidePage& page, bool across)
{
    auto* s = new UnitSpin(2);
    s->trimmed = true;
    s->resolution = [dpi = page.dpi] { return dpi; };
    s->whole = [full = across ? page.width : page.height] { return full; };
    s->setObjectName(QLatin1String(name));
    s->setRange(-30000, 30000);
    s->setUnit(page.unit);
    s->setValue(value);
    return s;
}

// Liste Couleur : « Personnalisée » (la couleur des préférences) puis les couleurs nommées de Photoshop ; un choix
// hors liste ouvre le sélecteur de couleurs
struct ColorChoice {
    QComboBox* combo;
    std::optional<img::Rgba8> color;
};
ColorChoice colorChoice(QDialog*, const std::optional<img::Rgba8>& current)
{
    ColorChoice c{new QComboBox, current};
    c.combo->addItem(QObject::tr("Couleur des préférences"));
    const std::pair<const char*, QColor> named[] = {{QT_TRANSLATE_NOOP("Guides", "Bleu clair"), QColor(74, 132, 255)},
                                                    {QT_TRANSLATE_NOOP("Guides", "Vert clair"), QColor(74, 255, 74)},
                                                    {QT_TRANSLATE_NOOP("Guides", "Rouge"), QColor(255, 0, 0)},
                                                    {QT_TRANSLATE_NOOP("Guides", "Jaune"), QColor(255, 255, 0)},
                                                    {QT_TRANSLATE_NOOP("Guides", "Magenta"), QColor(255, 0, 255)},
                                                    {QT_TRANSLATE_NOOP("Guides", "Cyan"), QColor(74, 255, 255)},
                                                    {QT_TRANSLATE_NOOP("Guides", "Gris clair"), QColor(192, 192, 192)},
                                                    {QT_TRANSLATE_NOOP("Guides", "Noir"), QColor(0, 0, 0)}};
    for (const auto& [name, color] : named) c.combo->addItem(QCoreApplication::translate("Guides", name), color);
    c.combo->addItem(QObject::tr("Personnalisée…"));
    if (current) {
        const QColor q(current->r, current->g, current->b);
        int found = -1;
        for (int i = 1; i < c.combo->count() - 1; ++i)
            if (c.combo->itemData(i).value<QColor>() == q) found = i;
        c.combo->setCurrentIndex(found >= 0 ? found : c.combo->count() - 1);
    }
    return c;
}

std::optional<img::Rgba8> readColor(QDialog* dialog, QComboBox* combo, const std::optional<img::Rgba8>& custom)
{
    const int i = combo->currentIndex();
    if (i == 0) return std::nullopt;
    if (i == combo->count() - 1) return custom;
    const QColor q = combo->itemData(i).value<QColor>();
    (void)dialog;
    return img::Rgba8{static_cast<uint8_t>(q.red()), static_cast<uint8_t>(q.green()), static_cast<uint8_t>(q.blue()), 255};
}

void wireCustom(QDialog* dialog, QComboBox* combo, std::optional<img::Rgba8>& custom, const QColor& fallback)
{
    QObject::connect(combo, &QComboBox::activated, dialog, [=, &custom](int i) {
        if (i != combo->count() - 1) return;
        const QColor start = custom ? QColor(custom->r, custom->g, custom->b) : fallback;
        const QColor q = ColorPickerDialog::getColor(start, dialog, QObject::tr("Sélecteur de couleurs (couleur des repères)"));
        if (q.isValid()) custom = img::Rgba8{static_cast<uint8_t>(q.red()), static_cast<uint8_t>(q.green()), static_cast<uint8_t>(q.blue()), 255};
    });
}

QDialogButtonBox* okCancel(QDialog* dialog)
{
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    return buttons;
}

} // namespace

std::optional<img::Guide> askNewGuide(QWidget* parent, const QColor& preferenceColor, const GuidePage& page)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Nouveau repère"));
    auto* root = new QVBoxLayout(&dialog);
    auto* orient = new QGroupBox(QObject::tr("Orientation"));
    auto* ol = new QVBoxLayout(orient);
    auto* horizontal = new QRadioButton(QObject::tr("Horizontale"));
    auto* vertical = new QRadioButton(QObject::tr("Verticale"));
    vertical->setObjectName(QStringLiteral("guideVertical"));
    vertical->setChecked(true);
    ol->addWidget(horizontal);
    ol->addWidget(vertical);
    root->addWidget(orient);
    auto* form = new QFormLayout;
    // Le pourcentage suit l'orientation choisie au moment de la frappe
    QDoubleSpinBox* position = pixels(0, "guidePosition", page, true);
    auto* placed = static_cast<UnitSpin*>(position);
    placed->whole = [vertical, page] { return vertical->isChecked() ? page.width : page.height; };
    QObject::connect(vertical, &QRadioButton::toggled, placed, [placed, page] { // en %, la même part de l'autre côté
        if (page.unit != 6) return;
        const double part = placed->value() / (placed->whole() == page.width ? page.height : page.width);
        placed->setUnit(6);
        placed->setValue(part * placed->whole());
    });
    placed->sums = true;
    form->addRow(QObject::tr("Position :"), position);
    ColorChoice color = colorChoice(&dialog, std::nullopt);
    wireCustom(&dialog, color.combo, color.color, preferenceColor);
    form->addRow(QObject::tr("Couleur :"), color.combo);
    root->addLayout(form);
    root->addWidget(okCancel(&dialog));
    if (dialog.exec() != QDialog::Accepted) return std::nullopt;
    img::Guide g;
    g.vertical = vertical->isChecked();
    g.position = position->value();
    g.color = readColor(&dialog, color.combo, color.color);
    return g;
}

std::optional<img::GuideLayout> askGuideLayout(QWidget* parent, const std::function<void(const std::optional<img::GuideLayout>&)>& preview, const GuidePage& page,
                                               const QColor& preferenceColor)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Nouvelle disposition de repères"));
    auto* root = new QVBoxLayout(&dialog);
    auto* presetRow = new QFormLayout;
    auto* preset = new QComboBox;
    preset->setObjectName(QStringLiteral("guidePreset"));
    preset->addItems({QObject::tr("Personnalisé"), QObject::tr("5 colonnes, 3 lignes"), QObject::tr("8 colonnes"), QObject::tr("12 colonnes")});
    presetRow->addRow(QObject::tr("Paramètre prédéfini :"), preset);
    auto* target = new QComboBox;
    target->addItems({QObject::tr("Zone de travail"), QObject::tr("Plans de travail sélectionnés")});
    target->setObjectName(QStringLiteral("guideTarget"));
    target->setEnabled(page.boardWidth > 0); // aucun plan de travail choisi : toujours la zone de travail
    presetRow->addRow(QObject::tr("Cible :"), target);
    ColorChoice color = colorChoice(&dialog, std::nullopt);
    color.combo->setObjectName(QStringLiteral("guideColor"));
    wireCustom(&dialog, color.combo, color.color, preferenceColor);
    presetRow->addRow(QObject::tr("Couleur :"), color.combo);
    root->addLayout(presetRow);

    // Un pourcentage se compte sur la cible choisie
    const auto length = [&](double value, bool across) {
        auto* s = static_cast<UnitSpin*>(pixels(value, "", page, across));
        s->whole = [target, page, across] {
            const bool board = target->currentIndex() == 1;
            return across ? (board ? page.boardWidth : page.width) : board ? page.boardHeight : page.height;
        };
        s->setRange(0, 30000);
        s->keepsPercent = true;
        return s;
    };
    // Colonnes et Lignes : Nombre, Largeur (Hauteur), Gouttière ; chaque groupe s'active par sa case
    const auto block = [&](const QString& title, const QString& sizeLabel, const char* prefix) {
        auto* box = new QGroupBox(title);
        box->setCheckable(true);
        box->setChecked(QLatin1String(prefix) == QLatin1String("columns"));
        box->setObjectName(QLatin1String(prefix));
        auto* f = new QFormLayout(box);
        auto* count = new QSpinBox;
        count->setObjectName(QLatin1String(prefix) + QStringLiteral("Count"));
        count->setRange(1, 1000);
        count->setValue(8);
        const bool across = QLatin1String(prefix) == QLatin1String("columns");
        QDoubleSpinBox* size = length(0, across);
        size->setObjectName(QLatin1String(prefix) + QStringLiteral("Size"));
        size->setSpecialValueText(QObject::tr("(automatique)"));
        QDoubleSpinBox* gutter = length(across ? 20 : 0, across);
        gutter->setObjectName(QLatin1String(prefix) + QStringLiteral("Gutter"));
        f->addRow(QObject::tr("Nombre"), count);
        f->addRow(sizeLabel, size);
        f->addRow(QObject::tr("Gouttière"), gutter);
        return std::tuple{box, count, size, gutter};
    };
    auto [colBox, colCount, colWidth, colGutter] = block(QObject::tr("Colonnes"), QObject::tr("Largeur"), "columns");
    auto [rowBox, rowCount, rowHeight, rowGutter] = block(QObject::tr("Lignes"), QObject::tr("Hauteur"), "rows");
    auto* blocks = new QHBoxLayout;
    blocks->addWidget(colBox);
    blocks->addWidget(rowBox);
    root->addLayout(blocks);
    auto* marginBox = new QGroupBox(QObject::tr("Marge"));
    marginBox->setCheckable(true);
    marginBox->setChecked(false);
    marginBox->setObjectName(QStringLiteral("margin"));
    auto* mg = new QGridLayout(marginBox);
    QDoubleSpinBox* margins[4];
    const char* names[4] = {QT_TRANSLATE_NOOP("Guides", "Haut"), QT_TRANSLATE_NOOP("Guides", "Gauche"), QT_TRANSLATE_NOOP("Guides", "Bas"), QT_TRANSLATE_NOOP("Guides", "Droite")};
    for (int i = 0; i < 4; ++i) {
        margins[i] = length(0, i % 2 == 1);
        margins[i]->setObjectName(QStringLiteral("margin%1").arg(i));
        mg->addWidget(new QLabel(QCoreApplication::translate("Guides", names[i])), 0, i);
        mg->addWidget(margins[i], 1, i);
    }
    root->addWidget(marginBox);
    auto* center = new QCheckBox(QObject::tr("Centrer les colonnes"));
    center->setObjectName(QStringLiteral("centerColumns"));
    auto* clear = new QCheckBox(QObject::tr("Effacer les repères existants"));
    clear->setObjectName(QStringLiteral("clearExisting"));
    auto* showPreview = new QCheckBox(QObject::tr("Aperçu"));
    showPreview->setChecked(true);
    root->addWidget(center);
    root->addWidget(clear);
    root->addWidget(showPreview);
    root->addWidget(okCancel(&dialog));

    const std::array<QDoubleSpinBox*, 8> lengths{colWidth, colGutter, rowHeight, rowGutter, margins[0], margins[1], margins[2], margins[3]};
    const auto read = [&] {
        img::GuideLayout l;
        if (colBox->isChecked()) {
            l.columns = colCount->value();
            l.width = colWidth->value();
            l.gutter = colGutter->value();
        }
        if (rowBox->isChecked()) {
            l.rows = rowCount->value();
            l.height = rowHeight->value();
            l.rowGutter = rowGutter->value();
        }
        if (marginBox->isChecked()) {
            l.top = margins[0]->value();
            l.left = margins[1]->value();
            l.bottom = margins[2]->value();
            l.right = margins[3]->value();
        }
        l.center = center->isChecked();
        l.clear = clear->isChecked();
        l.artboards = target->currentIndex() == 1;
        l.color = readColor(&dialog, color.combo, color.color);
        // Un pourcentage le reste : chaque plan de travail prend la part de sa propre taille
        double* const values[8] = {&l.width, &l.gutter, &l.height, &l.rowGutter, &l.top, &l.left, &l.bottom, &l.right};
        for (size_t i = 0; i < 8; ++i) {
            const auto* s = static_cast<UnitSpin*>(lengths[i]);
            if (s->unit() != 6 || s->whole() <= 0) continue;
            l.percent[i] = true;
            *values[i] *= 100 / s->whole();
        }
        return l;
    };
    // La disposition validée en dernier revient à l'ouverture, avec son paramètre prédéfini (PhotoCraft 4fd852cdde)
    const QString key = QStringLiteral("dialogs/guideLayout");
    const std::array<QGroupBox*, 3> groups{colBox, rowBox, marginBox};
    if (const QStringList v = QSettings().value(key).toStringList(); v.size() == 16 || v.size() == 17) {
        if (v.size() == 17 && target->isEnabled()) target->setCurrentIndex(v[16].toInt() != 0);
        colCount->setValue(v[0].toInt());
        rowCount->setValue(v[1].toInt());
        for (size_t i = 0; i < 8; ++i) {
            const QString& kept = v[qsizetype(i) + 2];
            auto* s = static_cast<UnitSpin*>(lengths[i]);
            if (kept.endsWith(QLatin1Char('%'))) s->setUnit(6);
            s->setValue(kept.endsWith(QLatin1Char('%')) ? kept.chopped(1).toDouble() * s->whole() / 100 : kept.toDouble());
        }
        for (size_t i = 0; i < 3; ++i) groups[i]->setChecked(v[qsizetype(i) + 10].toInt() != 0);
        center->setChecked(v[13].toInt() != 0);
        clear->setChecked(v[14].toInt() != 0);
        preset->setCurrentIndex(std::clamp(v[15].toInt(), 0, 3));
    }
    bool applying = false;
    const auto update = [&] {
        if (!applying) preview(showPreview->isChecked() ? std::optional(read()) : std::nullopt);
    };
    // Un paramètre prédéfini remplit colonnes, lignes et gouttières, sans marge ; tout autre réglage ramène « Personnalisé »
    QObject::connect(preset, &QComboBox::currentIndexChanged, &dialog, [&](int i) {
        if (i < 1 || applying) return;
        applying = true;
        colBox->setChecked(true);
        colCount->setValue(i == 1 ? 5 : i == 2 ? 8 : 12);
        rowBox->setChecked(i == 1);
        rowCount->setValue(i == 1 ? 3 : 1);
        for (QDoubleSpinBox* s : lengths) {
            static_cast<UnitSpin*>(s)->setUnit(page.unit);
            s->setValue(0);
        }
        colGutter->setValue(i == 1 ? 0 : i == 2 ? 20 : 24);
        marginBox->setChecked(true);
        center->setChecked(false);
        applying = false;
        update();
    });
    const auto custom = [&] {
        if (!applying) preset->setCurrentIndex(0);
    };
    for (QGroupBox* b : groups) QObject::connect(b, &QGroupBox::toggled, &dialog, custom);
    for (QSpinBox* s : {colCount, rowCount}) QObject::connect(s, &QSpinBox::valueChanged, &dialog, custom);
    for (QDoubleSpinBox* s : lengths) QObject::connect(s, &QDoubleSpinBox::valueChanged, &dialog, custom);
    QObject::connect(center, &QCheckBox::toggled, &dialog, custom);
    for (QGroupBox* b : {colBox, rowBox, marginBox}) QObject::connect(b, &QGroupBox::toggled, &dialog, update);
    for (QSpinBox* s : {colCount, rowCount}) QObject::connect(s, &QSpinBox::valueChanged, &dialog, update);
    for (QDoubleSpinBox* s : lengths) {
        QObject::connect(s, &QDoubleSpinBox::valueChanged, &dialog, update);
        QObject::connect(s, &QDoubleSpinBox::editingFinished, &dialog, update); // un % tapé vaut alors pour chaque plan
    }
    QObject::connect(target, &QComboBox::currentIndexChanged, &dialog, [&] {
        // Un champ en % garde sa part de la cible
        applying = true;
        const bool board = target->currentIndex() == 1;
        for (size_t i = 0; i < lengths.size(); ++i) {
            if (static_cast<UnitSpin*>(lengths[i])->unit() != 6) continue;
            const bool across = i < 2 || i == 5 || i == 7;
            const double all = across ? page.width : page.height, part = across ? page.boardWidth : page.boardHeight;
            lengths[i]->setValue(lengths[i]->value() * (board ? part / all : all / part));
            static_cast<UnitSpin*>(lengths[i])->setUnit(6);
        }
        applying = false;
        update();
    });
    for (QCheckBox* c : {center, clear, showPreview}) QObject::connect(c, &QCheckBox::toggled, &dialog, update);
    QObject::connect(color.combo, &QComboBox::activated, &dialog, update); // après le sélecteur de « Personnalisée… »
    update();
    const bool ok = dialog.exec() == QDialog::Accepted;
    preview(std::nullopt);
    if (!ok) return std::nullopt;
    QStringList kept{QString::number(colCount->value()), QString::number(rowCount->value())};
    for (QDoubleSpinBox* f : lengths) {
        const auto* s = static_cast<UnitSpin*>(f);
        kept << (s->unit() == 6 && s->whole() > 0 ? QString::number(s->value() * 100 / s->whole()) + QLatin1Char('%') : QString::number(s->value()));
    }
    for (const QGroupBox* b : groups) kept << QString::number(int(b->isChecked()));
    kept << QString::number(int(center->isChecked())) << QString::number(int(clear->isChecked())) << QString::number(preset->currentIndex());
    kept << QString::number(target->currentIndex());
    QSettings().setValue(key, kept);
    return read();
}

std::optional<GuideEdit> askEditGuides(QWidget* parent, const std::vector<img::Guide>& guides, const QColor& preferenceColor, const GuidePage& page)
{
    if (guides.empty()) return std::nullopt;
    QDialog dialog(parent);
    dialog.setWindowTitle(guides.size() == 1 ? QObject::tr("Modifier le repère") : QObject::tr("Modifier les repères sélectionnés"));
    auto* root = new QVBoxLayout(&dialog);
    auto* form = new QFormLayout;
    QDoubleSpinBox* position = nullptr;
    if (guides.size() == 1) {
        form->addRow(QObject::tr("Orientation :"), new QLabel(guides[0].vertical ? QObject::tr("Verticale") : QObject::tr("Horizontale")));
        position = pixels(guides[0].position, "guidePosition", page, guides[0].vertical);
        form->addRow(QObject::tr("Position :"), position);
    }
    ColorChoice color = colorChoice(&dialog, guides[0].color);
    wireCustom(&dialog, color.combo, color.color, preferenceColor);
    form->addRow(QObject::tr("Couleur :"), color.combo);
    root->addLayout(form);
    root->addWidget(okCancel(&dialog));
    if (dialog.exec() != QDialog::Accepted) return std::nullopt;
    GuideEdit e;
    if (position) e.position = position->value();
    e.color = readColor(&dialog, color.combo, color.color);
    return e;
}
