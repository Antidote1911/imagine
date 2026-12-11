#include "guidedialogs.h"
#include "colorpicker.h"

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
#include <QSpinBox>
#include <QVBoxLayout>

namespace {

QDoubleSpinBox* pixels(double value, const char* name)
{
    auto* s = new QDoubleSpinBox;
    s->setObjectName(QLatin1String(name));
    s->setRange(-30000, 30000);
    s->setDecimals(0);
    s->setSuffix(QObject::tr(" px"));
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
        const QColor q = ColorPickerDialog::getColor(start, dialog, QObject::tr("Couleur du repère"));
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

std::optional<img::Guide> askNewGuide(QWidget* parent, const QColor& preferenceColor)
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
    QDoubleSpinBox* position = pixels(0, "guidePosition");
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

std::optional<img::GuideLayout> askGuideLayout(QWidget* parent, const std::function<void(const std::optional<img::GuideLayout>&)>& preview)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Nouvelle disposition de repères"));
    auto* root = new QVBoxLayout(&dialog);
    auto* presetRow = new QFormLayout;
    auto* preset = new QComboBox;
    preset->addItem(QObject::tr("Personnalisé"));
    preset->setEnabled(false); // les paramètres prédéfinis ne sont pas encore faits
    presetRow->addRow(QObject::tr("Paramètre prédéfini :"), preset);
    auto* target = new QComboBox;
    target->addItems({QObject::tr("Zone de travail"), QObject::tr("Plans de travail sélectionnés")});
    target->setEnabled(false); // pas de plans de travail : toujours la zone de travail
    presetRow->addRow(QObject::tr("Cible :"), target);
    root->addLayout(presetRow);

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
        QDoubleSpinBox* size = pixels(0, "");
        size->setRange(0, 30000);
        size->setSpecialValueText(QObject::tr("(automatique)"));
        QDoubleSpinBox* gutter = pixels(QLatin1String(prefix) == QLatin1String("columns") ? 20 : 0, "");
        gutter->setRange(0, 30000);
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
        margins[i] = pixels(0, "");
        margins[i]->setRange(0, 30000);
        margins[i]->setObjectName(QStringLiteral("margin%1").arg(i));
        mg->addWidget(new QLabel(QCoreApplication::translate("Guides", names[i])), 0, i);
        mg->addWidget(margins[i], 1, i);
    }
    root->addWidget(marginBox);
    auto* center = new QCheckBox(QObject::tr("Centrer les colonnes"));
    auto* clear = new QCheckBox(QObject::tr("Effacer les repères existants"));
    clear->setObjectName(QStringLiteral("clearExisting"));
    auto* showPreview = new QCheckBox(QObject::tr("Aperçu"));
    showPreview->setChecked(true);
    root->addWidget(center);
    root->addWidget(clear);
    root->addWidget(showPreview);
    root->addWidget(okCancel(&dialog));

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
        return l;
    };
    const auto update = [&] { preview(showPreview->isChecked() ? std::optional(read()) : std::nullopt); };
    for (QGroupBox* b : {colBox, rowBox, marginBox}) QObject::connect(b, &QGroupBox::toggled, &dialog, update);
    for (QSpinBox* s : {colCount, rowCount}) QObject::connect(s, &QSpinBox::valueChanged, &dialog, update);
    for (QDoubleSpinBox* s : {colWidth, colGutter, rowHeight, rowGutter, margins[0], margins[1], margins[2], margins[3]})
        QObject::connect(s, &QDoubleSpinBox::valueChanged, &dialog, update);
    for (QCheckBox* c : {center, clear, showPreview}) QObject::connect(c, &QCheckBox::toggled, &dialog, update);
    update();
    const bool ok = dialog.exec() == QDialog::Accepted;
    preview(std::nullopt);
    if (!ok) return std::nullopt;
    return read();
}

std::optional<GuideEdit> askEditGuides(QWidget* parent, const std::vector<img::Guide>& guides, const QColor& preferenceColor)
{
    if (guides.empty()) return std::nullopt;
    QDialog dialog(parent);
    dialog.setWindowTitle(guides.size() == 1 ? QObject::tr("Modifier le repère") : QObject::tr("Modifier les repères sélectionnés"));
    auto* root = new QVBoxLayout(&dialog);
    auto* form = new QFormLayout;
    QDoubleSpinBox* position = nullptr;
    if (guides.size() == 1) {
        form->addRow(QObject::tr("Orientation :"), new QLabel(guides[0].vertical ? QObject::tr("Verticale") : QObject::tr("Horizontale")));
        position = pixels(guides[0].position, "guidePosition");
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
