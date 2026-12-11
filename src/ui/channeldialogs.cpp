#include "channeldialogs.h"
#include "colorpicker.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

namespace {

// OK et Annuler à droite, comme les boîtes de Photoshop
QVBoxLayout* buttons(QDialog& dlg, QHBoxLayout* root)
{
    auto* right = new QVBoxLayout;
    auto* ok = new QPushButton(QObject::tr("OK"));
    ok->setDefault(true);
    auto* cancel = new QPushButton(QObject::tr("Annuler"));
    right->addWidget(ok);
    right->addWidget(cancel);
    right->addStretch();
    root->addLayout(right);
    QObject::connect(ok, &QPushButton::clicked, &dlg, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    return right;
}

constexpr img::Mask::Op kOps[] = {img::Mask::Op::Replace, img::Mask::Op::Add, img::Mask::Op::Subtract, img::Mask::Op::Intersect};

} // namespace

std::optional<SaveSelection> askSaveSelection(QWidget* parent, const QStringList& channels, const QString& defaultName)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("Mémoriser la sélection"));
    auto* root = new QHBoxLayout(&dlg);
    auto* left = new QVBoxLayout;
    auto* dest = new QGroupBox(QObject::tr("Destination"));
    auto* g = new QGridLayout(dest);
    auto* document = new QComboBox;
    document->addItem(QObject::tr("Document actif"));
    document->setEnabled(false); // un seul document : le document actif
    auto* channel = new QComboBox;
    channel->setObjectName(QStringLiteral("saveChannel"));
    channel->addItem(QObject::tr("Nouvelle"));
    channel->addItems(channels);
    auto* name = new QLineEdit(defaultName);
    name->setObjectName(QStringLiteral("channelName"));
    g->addWidget(new QLabel(QObject::tr("Document :")), 0, 0);
    g->addWidget(document, 0, 1);
    g->addWidget(new QLabel(QObject::tr("Couche :")), 1, 0);
    g->addWidget(channel, 1, 1);
    g->addWidget(new QLabel(QObject::tr("Nom :")), 2, 0);
    g->addWidget(name, 2, 1);
    left->addWidget(dest);
    auto* opBox = new QGroupBox(QObject::tr("Opération"));
    auto* ov = new QVBoxLayout(opBox);
    auto* group = new QButtonGroup(&dlg);
    const QStringList labels{QObject::tr("Nouvelle couche"), QObject::tr("Ajouter à la couche"), QObject::tr("Soustraire de la couche"),
                             QObject::tr("Intersection avec la couche")};
    for (int i = 0; i < 4; ++i) {
        auto* b = new QRadioButton(labels[i]);
        b->setObjectName(QStringLiteral("saveOp%1").arg(i));
        group->addButton(b, i);
        ov->addWidget(b);
    }
    group->button(0)->setChecked(true);
    left->addWidget(opBox);
    root->addLayout(left, 1);
    buttons(dlg, root);
    // Nouvelle couche : le nom ; couche existante : « Remplacer la couche » et les trois opérations
    const auto sync = [&] {
        const bool fresh = channel->currentIndex() == 0;
        name->setEnabled(fresh);
        group->button(0)->setText(fresh ? QObject::tr("Nouvelle couche") : QObject::tr("Remplacer la couche"));
        for (int i = 1; i < 4; ++i) group->button(i)->setEnabled(!fresh);
        if (fresh) group->button(0)->setChecked(true);
    };
    QObject::connect(channel, &QComboBox::currentIndexChanged, &dlg, sync);
    sync();
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return SaveSelection{channel->currentIndex() - 1, name->text().trimmed(), kOps[group->checkedId()]};
}

std::optional<LoadSelection> askLoadSelection(QWidget* parent, const QStringList& sources, bool hasSelection)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("Récupérer la sélection"));
    auto* root = new QHBoxLayout(&dlg);
    auto* left = new QVBoxLayout;
    auto* src = new QGroupBox(QObject::tr("Source"));
    auto* g = new QGridLayout(src);
    auto* document = new QComboBox;
    document->addItem(QObject::tr("Document actif"));
    document->setEnabled(false);
    auto* channel = new QComboBox;
    channel->setObjectName(QStringLiteral("loadChannel"));
    channel->addItems(sources);
    auto* invert = new QCheckBox(QObject::tr("Inverser"));
    invert->setObjectName(QStringLiteral("invert"));
    g->addWidget(new QLabel(QObject::tr("Document :")), 0, 0);
    g->addWidget(document, 0, 1);
    g->addWidget(new QLabel(QObject::tr("Couche :")), 1, 0);
    g->addWidget(channel, 1, 1);
    g->addWidget(invert, 2, 0, 1, 2);
    left->addWidget(src);
    auto* opBox = new QGroupBox(QObject::tr("Opération"));
    auto* ov = new QVBoxLayout(opBox);
    auto* group = new QButtonGroup(&dlg);
    const QStringList labels{QObject::tr("Nouvelle sélection"), QObject::tr("Ajouter à la sélection"), QObject::tr("Soustraire de la sélection"),
                             QObject::tr("Intersection avec la sélection")};
    for (int i = 0; i < 4; ++i) {
        auto* b = new QRadioButton(labels[i]);
        b->setEnabled(i == 0 || hasSelection);
        group->addButton(b, i);
        ov->addWidget(b);
    }
    group->button(0)->setChecked(true);
    left->addWidget(opBox);
    root->addLayout(left, 1);
    buttons(dlg, root);
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return LoadSelection{channel->currentIndex(), invert->isChecked(), kOps[group->checkedId()]};
}

std::optional<img::AlphaChannel> askChannelOptions(QWidget* parent, const img::AlphaChannel& start)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("Options de couche"));
    img::AlphaChannel out = start;
    auto* root = new QHBoxLayout(&dlg);
    auto* left = new QVBoxLayout;
    auto* line = new QHBoxLayout;
    auto* name = new QLineEdit(QString::fromStdString(start.name));
    name->setObjectName(QStringLiteral("channelName"));
    line->addWidget(new QLabel(QObject::tr("Nom :")));
    line->addWidget(name, 1);
    left->addLayout(line);
    auto* indicates = new QGroupBox(QObject::tr("La couleur indique :"));
    auto* iv = new QVBoxLayout(indicates);
    auto* masked = new QRadioButton(QObject::tr("Zones masquées"));
    auto* selected = new QRadioButton(QObject::tr("Zones sélectionnées"));
    selected->setObjectName(QStringLiteral("selectedAreas"));
    auto* spot = new QRadioButton(QObject::tr("Ton direct"));
    spot->setEnabled(false); // pas de couches de ton direct
    (start.selectedAreas ? selected : masked)->setChecked(true);
    iv->addWidget(masked);
    iv->addWidget(selected);
    iv->addWidget(spot);
    left->addWidget(indicates);
    auto* colorBox = new QGroupBox(QObject::tr("Couleur"));
    auto* ch = new QHBoxLayout(colorBox);
    auto* swatch = new QToolButton;
    swatch->setIconSize({36, 18});
    const auto paint = [swatch, &out] {
        QPixmap pm(36, 18);
        pm.fill(QColor::fromRgbF(out.color[0], out.color[1], out.color[2]));
        QPainter p(&pm);
        p.setPen(QColor(120, 120, 120));
        p.drawRect(pm.rect().adjusted(0, 0, -1, -1));
        swatch->setIcon(QIcon(pm));
    };
    paint();
    QObject::connect(swatch, &QToolButton::clicked, &dlg, [&] {
        const QColor c = ColorPickerDialog::getColor(QColor::fromRgbF(out.color[0], out.color[1], out.color[2]), &dlg, QObject::tr("Sélecteur de couleurs"));
        if (!c.isValid()) return;
        out.color = {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())};
        paint();
    });
    auto* opacity = new QSpinBox;
    opacity->setRange(0, 100);
    opacity->setSuffix(QStringLiteral(" %"));
    opacity->setValue(static_cast<int>(std::lround(start.opacity * 100)));
    opacity->setObjectName(QStringLiteral("channelOpacity"));
    ch->addWidget(swatch);
    ch->addWidget(new QLabel(QObject::tr("Opacité :")));
    ch->addWidget(opacity);
    ch->addStretch();
    left->addWidget(colorBox);
    root->addLayout(left, 1);
    buttons(dlg, root);
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    if (!name->text().trimmed().isEmpty()) out.name = name->text().trimmed().toStdString();
    out.selectedAreas = selected->isChecked();
    out.opacity = opacity->value() / 100.f;
    return out;
}

std::optional<MaskDisplay> askMaskDisplayOptions(QWidget* parent, const MaskDisplay& start)
{
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("maskDisplayOptions"));
    dlg.setWindowTitle(QObject::tr("Options d'affichage du masque de fusion"));
    MaskDisplay out = start;
    auto* root = new QHBoxLayout(&dlg);
    auto* colorBox = new QGroupBox(QObject::tr("Couleur"));
    auto* ch = new QHBoxLayout(colorBox);
    auto* swatch = new QToolButton;
    swatch->setObjectName(QStringLiteral("maskOverlayColor"));
    swatch->setIconSize({36, 18});
    const auto paint = [swatch, &out] {
        QPixmap pm(36, 18);
        pm.fill(out.color);
        QPainter p(&pm);
        p.setPen(QColor(120, 120, 120));
        p.drawRect(pm.rect().adjusted(0, 0, -1, -1));
        swatch->setIcon(QIcon(pm));
    };
    paint();
    QObject::connect(swatch, &QToolButton::clicked, &dlg, [&] {
        const QColor c = ColorPickerDialog::getColor(out.color, &dlg, QObject::tr("Sélecteur de couleurs"));
        if (!c.isValid()) return;
        out.color = c;
        paint();
    });
    auto* opacity = new QSpinBox;
    opacity->setObjectName(QStringLiteral("maskOverlayOpacity"));
    opacity->setRange(0, 100);
    opacity->setSuffix(QStringLiteral(" %"));
    opacity->setValue(start.opacity);
    ch->addWidget(swatch);
    ch->addWidget(new QLabel(QObject::tr("Opacité :")));
    ch->addWidget(opacity);
    ch->addStretch();
    root->addWidget(colorBox, 1);
    buttons(dlg, root);
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    out.opacity = opacity->value();
    return out;
}
