#include "slicedialogs.h"
#include "colorpicker.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QRadioButton>
#include <QSpinBox>
#include <QVBoxLayout>

std::optional<img::Slice> askSliceOptions(QWidget* parent, const img::Slice& slice, QSize document)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Options de tranche"));
    auto* root = new QVBoxLayout(&dialog);
    auto* typeRow = new QFormLayout;
    auto* type = new QComboBox;
    type->setObjectName(QStringLiteral("sliceType"));
    type->addItems({QObject::tr("Image"), QObject::tr("Aucune image"), QObject::tr("Tableau")});
    type->setCurrentIndex(static_cast<int>(slice.kind));
    typeRow->addRow(QObject::tr("Type de tranche :"), type);
    root->addLayout(typeRow);

    // Image (et Tableau) : nom, URL, cible, texte du message, balise Alt
    auto* image = new QWidget;
    auto* imageForm = new QFormLayout(image);
    imageForm->setContentsMargins(0, 0, 0, 0);
    const auto field = [&](QFormLayout* form, const QString& label, const std::string& value, const char* name) {
        auto* e = new QLineEdit(QString::fromStdString(value));
        e->setObjectName(QLatin1String(name));
        form->addRow(label, e);
        return e;
    };
    QLineEdit* name = field(imageForm, QObject::tr("Nom :"), slice.name, "sliceName");
    QLineEdit* url = field(imageForm, QObject::tr("URL :"), slice.url, "sliceUrl");
    QLineEdit* target = field(imageForm, QObject::tr("Cible :"), slice.target, "sliceTarget");
    QLineEdit* message = field(imageForm, QObject::tr("Texte du message :"), slice.message, "sliceMessage");
    QLineEdit* alt = field(imageForm, QObject::tr("Balise Alt :"), slice.alt, "sliceAlt");
    root->addWidget(image);

    // Aucune image : texte de la cellule, format HTML, alignement de la cellule
    auto* cell = new QWidget;
    auto* cellLayout = new QVBoxLayout(cell);
    cellLayout->setContentsMargins(0, 0, 0, 0);
    cellLayout->addWidget(new QLabel(QObject::tr("Texte affiché dans la cellule :")));
    auto* cellText = new QPlainTextEdit(QString::fromStdString(slice.cellText));
    cellText->setObjectName(QStringLiteral("sliceCellText"));
    cellText->setFixedHeight(80);
    cellLayout->addWidget(cellText);
    auto* html = new QCheckBox(QObject::tr("Le texte est au format HTML"));
    html->setChecked(slice.cellHtml);
    cellLayout->addWidget(html);
    auto* alignBox = new QGroupBox(QObject::tr("Alignement de la cellule"));
    auto* alignForm = new QFormLayout(alignBox);
    auto* hAlign = new QComboBox;
    hAlign->addItems({QObject::tr("Par défaut"), QObject::tr("Gauche"), QObject::tr("Centre"), QObject::tr("Droite")});
    hAlign->setCurrentIndex(slice.hAlign);
    auto* vAlign = new QComboBox;
    vAlign->addItems({QObject::tr("Par défaut"), QObject::tr("Haut"), QObject::tr("Ligne de base"), QObject::tr("Milieu"), QObject::tr("Bas")});
    vAlign->setCurrentIndex(slice.vAlign);
    alignForm->addRow(QObject::tr("Horiz. :"), hAlign);
    alignForm->addRow(QObject::tr("Vert. :"), vAlign);
    cellLayout->addWidget(alignBox);
    root->addWidget(cell);

    // Dimensions
    auto* dims = new QGroupBox(QObject::tr("Dimensions"));
    auto* grid = new QGridLayout(dims);
    const auto spin = [&](int value, int lo, int hi, const char* objName) {
        auto* s = new QSpinBox;
        s->setObjectName(QLatin1String(objName));
        s->setRange(lo, hi);
        s->setValue(value);
        return s;
    };
    QSpinBox* x = spin(slice.rect.x, 0, document.width() - 1, "sliceX");
    QSpinBox* y = spin(slice.rect.y, 0, document.height() - 1, "sliceY");
    QSpinBox* w = spin(slice.rect.w, 1, document.width(), "sliceW");
    QSpinBox* h = spin(slice.rect.h, 1, document.height(), "sliceH");
    grid->addWidget(new QLabel(QObject::tr("X :")), 0, 0);
    grid->addWidget(x, 0, 1);
    grid->addWidget(new QLabel(QObject::tr("L :")), 0, 2);
    grid->addWidget(w, 0, 3);
    grid->addWidget(new QLabel(QObject::tr("Y :")), 1, 0);
    grid->addWidget(y, 1, 1);
    grid->addWidget(new QLabel(QObject::tr("H :")), 1, 2);
    grid->addWidget(h, 1, 3);
    root->addWidget(dims);

    // Couleur d'arrière-plan de la tranche
    auto* bgRow = new QFormLayout;
    auto* bg = new QComboBox;
    bg->addItems({QObject::tr("Aucune"), QObject::tr("Cache"), QObject::tr("Blanc"), QObject::tr("Noir"), QObject::tr("Autre…")});
    img::Rgba8 color = slice.background;
    const auto kindIndex = [&] {
        if (slice.backgroundKind == 0) return 0;
        if (slice.backgroundKind == 1) return 1;
        if (color.r == 255 && color.g == 255 && color.b == 255) return 2;
        if (color.r == 0 && color.g == 0 && color.b == 0) return 3;
        return 4;
    };
    bg->setCurrentIndex(kindIndex());
    QObject::connect(bg, &QComboBox::activated, &dialog, [&](int i) {
        if (i == 2) color = {255, 255, 255, 255};
        if (i == 3) color = {0, 0, 0, 255};
        if (i == 4) {
            const QColor c = ColorPickerDialog::getColor(QColor(color.r, color.g, color.b), &dialog, QObject::tr("Couleur d'arrière-plan de la tranche"));
            if (c.isValid()) color = {static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue()), 255};
        }
    });
    bgRow->addRow(QObject::tr("Couleur d'arrière-plan de la tranche :"), bg);
    root->addLayout(bgRow);

    const auto showKind = [&] {
        image->setVisible(type->currentIndex() != 1);
        cell->setVisible(type->currentIndex() == 1);
        dialog.adjustSize();
    };
    QObject::connect(type, &QComboBox::currentIndexChanged, &dialog, showKind);
    showKind();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    root->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) return std::nullopt;

    img::Slice out = slice;
    out.kind = static_cast<img::Slice::Kind>(type->currentIndex());
    out.name = name->text().toStdString();
    out.url = url->text().toStdString();
    out.target = target->text().toStdString();
    out.message = message->text().toStdString();
    out.alt = alt->text().toStdString();
    out.cellText = cellText->toPlainText().toStdString();
    out.cellHtml = html->isChecked();
    out.hAlign = static_cast<uint8_t>(hAlign->currentIndex());
    out.vAlign = static_cast<uint8_t>(vAlign->currentIndex());
    const int x0 = x->value(), y0 = y->value();
    out.rect = {x0, y0, std::min(w->value(), document.width() - x0), std::min(h->value(), document.height() - y0)};
    out.backgroundKind = static_cast<uint8_t>(bg->currentIndex() == 0 ? 0 : bg->currentIndex() == 1 ? 1 : 2);
    out.background = color;
    return out;
}

std::optional<SliceCuts> askDivideSlice(QWidget* parent, QSize slice, const std::function<void(const SliceCuts&)>& preview)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Diviser la tranche"));
    auto* root = new QVBoxLayout(&dialog);
    struct Axis {
        QCheckBox* on;
        QRadioButton* count;
        QRadioButton* pixels;
        QSpinBox* countValue;
        QSpinBox* pixelValue;
    };
    // Diviser horizontalement : des rangées (coupures horizontales) ; verticalement : des colonnes
    const auto axis = [&](const QString& title, const QString& countLabel, int length, const char* name) {
        auto* box = new QGroupBox;
        auto* grid = new QGridLayout(box);
        Axis a;
        a.on = new QCheckBox(title);
        a.on->setObjectName(QLatin1String(name));
        grid->addWidget(a.on, 0, 0, 1, 3);
        a.count = new QRadioButton;
        a.count->setChecked(true);
        a.countValue = new QSpinBox;
        a.countValue->setObjectName(QLatin1String(name) + QStringLiteral("Count"));
        a.countValue->setRange(1, std::max(1, length));
        a.countValue->setValue(std::min(2, length));
        grid->addWidget(a.count, 1, 0);
        grid->addWidget(a.countValue, 1, 1);
        grid->addWidget(new QLabel(countLabel), 1, 2);
        a.pixels = new QRadioButton;
        a.pixelValue = new QSpinBox;
        a.pixelValue->setRange(1, std::max(1, length));
        a.pixelValue->setValue(std::max(1, (length + 1) / 2));
        grid->addWidget(a.pixels, 2, 0);
        grid->addWidget(a.pixelValue, 2, 1);
        grid->addWidget(new QLabel(QObject::tr("pixels par tranche")), 2, 2);
        auto* group = new QButtonGroup(box);
        group->addButton(a.count);
        group->addButton(a.pixels);
        root->addWidget(box);
        return a;
    };
    Axis rows = axis(QObject::tr("Diviser horizontalement en"), QObject::tr("tranches de haut en bas, espacement régulier"), slice.height(), "divideRows");
    Axis cols = axis(QObject::tr("Diviser verticalement en"), QObject::tr("tranches dans la largeur, espacement régulier"), slice.width(), "divideColumns");
    auto* showPreview = new QCheckBox(QObject::tr("Aperçu"));
    showPreview->setChecked(true);
    root->addWidget(showPreview);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    root->addWidget(buttons);

    const auto cuts = [&] {
        SliceCuts c;
        const auto one = [](const Axis& a, int len) {
            if (!a.on->isChecked()) return std::vector<int>{};
            return a.count->isChecked() ? img::evenCuts(len, a.countValue->value()) : img::pixelCuts(len, a.pixelValue->value());
        };
        c.ys = one(rows, slice.height());
        c.xs = one(cols, slice.width());
        return c;
    };
    const auto update = [&] {
        for (const Axis* a : {&rows, &cols})
            for (QWidget* wdg : {static_cast<QWidget*>(a->count), static_cast<QWidget*>(a->pixels), static_cast<QWidget*>(a->countValue), static_cast<QWidget*>(a->pixelValue)})
                wdg->setEnabled(a->on->isChecked());
        preview(showPreview->isChecked() ? cuts() : SliceCuts{});
    };
    for (const Axis* a : {&rows, &cols}) {
        QObject::connect(a->on, &QCheckBox::toggled, &dialog, update);
        QObject::connect(a->count, &QRadioButton::toggled, &dialog, update);
        QObject::connect(a->countValue, &QSpinBox::valueChanged, &dialog, update);
        QObject::connect(a->pixelValue, &QSpinBox::valueChanged, &dialog, update);
    }
    QObject::connect(showPreview, &QCheckBox::toggled, &dialog, update);
    rows.on->setChecked(true);
    update();
    const bool ok = dialog.exec() == QDialog::Accepted;
    preview({});
    if (!ok) return std::nullopt;
    return cuts();
}
