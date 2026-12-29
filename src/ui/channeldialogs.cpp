#include "channeldialogs.h"
#include "colorpicker.h"

#include "core/document.h"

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
#include <QScopedValueRollback>
#include <QRadioButton>
#include <QSettings>
#include <QSet>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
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
    channel->addItems(channels); // « Nouvelle » vient en dernier, et c'est elle qui est choisie (PhotoCraft #31821)
    channel->addItem(QObject::tr("Nouvelle"));
    channel->setCurrentIndex(channel->count() - 1);
    channel->setProperty("actionLastIsFirst", true); // les actions déjà enregistrées comptent « Nouvelle » en premier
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
        const bool fresh = channel->currentIndex() == channel->count() - 1;
        name->setEnabled(fresh);
        group->button(0)->setText(fresh ? QObject::tr("Nouvelle couche") : QObject::tr("Remplacer la couche"));
        for (int i = 1; i < 4; ++i) group->button(i)->setEnabled(!fresh);
        if (fresh) group->button(0)->setChecked(true);
    };
    QObject::connect(channel, &QComboBox::currentIndexChanged, &dlg, sync);
    sync();
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return SaveSelection{channel->currentIndex() == channel->count() - 1 ? -1 : channel->currentIndex(), name->text(), kOps[group->checkedId()]};
}

std::optional<LoadSelection> askLoadSelection(QWidget* parent, const QStringList& sources, int first)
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
    channel->setCurrentIndex(first);
    auto* invert = new QCheckBox(QObject::tr("Inverser", "couche"));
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

namespace {
std::optional<img::AlphaChannel> channelForm(QWidget* parent, const img::AlphaChannel& start, bool newSpot, bool newChannel = false)
{
    QDialog dlg(parent);
    dlg.setObjectName(start.quickMask ? QStringLiteral("quickMaskOptions") : newSpot ? QStringLiteral("newSpotChannel") : newChannel ? QStringLiteral("newChannelOptions") : QStringLiteral("channelOptions"));
    dlg.setWindowTitle(start.quickMask ? QObject::tr("Options du mode Masque") : newSpot ? QObject::tr("Nouvelle couche de ton direct") : newChannel ? QObject::tr("Nouvelle couche") : QObject::tr("Options de couche"));
    img::AlphaChannel out = start;
    auto* root = new QHBoxLayout(&dlg);
    auto* left = new QVBoxLayout;
    QLineEdit* name = nullptr;
    if (!start.quickMask) {
        auto* line = new QHBoxLayout;
        name = new QLineEdit(QString::fromStdString(start.name));
        name->setObjectName(QStringLiteral("channelName"));
        if (!newSpot) name->setMaxLength(255); // PhotoCraft #31188
        line->addWidget(new QLabel(QObject::tr("Nom :")));
        line->addWidget(name, 1);
        left->addLayout(line);
    }
    auto* indicates = new QGroupBox(QObject::tr("La couleur indique :"));
    auto* iv = new QVBoxLayout(indicates);
    auto* masked = new QRadioButton(QObject::tr("Zones masquées"));
    auto* selected = new QRadioButton(QObject::tr("Zones sélectionnées"));
    selected->setObjectName(QStringLiteral("selectedAreas"));
    auto* spot = new QRadioButton(QObject::tr("Ton direct"));
    spot->setObjectName(QStringLiteral("spotColor"));
    spot->setEnabled(!start.quickMask);
    (start.spot ? spot : start.selectedAreas ? selected : masked)->setChecked(true);
    iv->addWidget(masked);
    iv->addWidget(selected);
    iv->addWidget(spot);
    spot->setVisible(!newChannel && !start.quickMask); // une nouvelle couche est une couche alpha
    left->addWidget(indicates);
    indicates->setVisible(!newSpot);
    auto* colorBox = new QGroupBox(newSpot ? QObject::tr("Caractéristiques de l'encre") : QObject::tr("Couleur"));
    auto* ch = new QHBoxLayout(colorBox);
    auto* swatch = new QToolButton;
    swatch->setObjectName(QStringLiteral("channelColor"));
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
        const auto show = [&](const QColor& c) { // PhotoCraft #9886
            const QScopedValueRollback shown(out.color, {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())});
            paint();
        };
        const QColor c = ColorPickerDialog::getColor(QColor::fromRgbF(out.color[0], out.color[1], out.color[2]), &dlg,
                                                    // Une couche alpha garde ce titre, même avec Ton direct choisi (PhotoCraft #32133)
                                                    newSpot || start.spot ? QObject::tr("Sélecteur de couleurs (ton direct)") : QObject::tr("Sélecteur de couleurs"), show);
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
    auto* opacityLabel = new QLabel;
    const auto label = [opacityLabel, spot, newSpot] { opacityLabel->setText(newSpot || spot->isChecked() ? QObject::tr("Densité :") : QObject::tr("Opacité :")); };
    label();
    QObject::connect(spot, &QRadioButton::toggled, &dlg, label);
    ch->addWidget(opacityLabel);
    ch->addWidget(opacity);
    ch->addStretch();
    left->addWidget(colorBox);
    root->addLayout(left, 1);
    buttons(dlg, root);
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    // Effacé, le nom d'une couche alpha redevient automatique ; un ton direct garde le sien (PhotoCraft #31187)
    if (name && ((name->text().isEmpty() && !newSpot && !start.spot) || !name->text().trimmed().isEmpty())) out.name = name->text().trimmed().toStdString();
    out.selectedAreas = selected->isChecked();
    out.spot = newSpot || spot->isChecked();
    out.opacity = opacity->value() / 100.f;
    return out;
}
} // namespace

std::optional<img::AlphaChannel> askChannelOptions(QWidget* parent, const img::AlphaChannel& start) { return channelForm(parent, start, false); }
std::optional<img::AlphaChannel> askNewSpotChannel(QWidget* parent, const img::AlphaChannel& start) { return channelForm(parent, start, true); }
std::optional<img::AlphaChannel> askNewChannel(QWidget* parent, const img::AlphaChannel& start) { return channelForm(parent, start, false, true); }

img::AlphaChannel newChannelStart(const QString& name)
{
    img::AlphaChannel c;
    c.name = name.toStdString();
    const QStringList kept = QSettings().value(QStringLiteral("channels/newChannel")).toStringList();
    if (kept.size() != 5) return c;
    c.selectedAreas = kept[0] == QLatin1String("1");
    for (qsizetype k = 0; k < 3; ++k) c.color[static_cast<size_t>(k)] = std::clamp(kept[k + 1].toFloat(), 0.f, 1.f);
    c.opacity = std::clamp(kept[4].toFloat(), 0.f, 1.f);
    return c;
}

void rememberNewChannel(const img::AlphaChannel& c)
{
    QStringList kept{c.selectedAreas ? QStringLiteral("1") : QStringLiteral("0")};
    for (const float v : c.color) kept << QString::number(v);
    kept << QString::number(c.opacity);
    QSettings().setValue(QStringLiteral("channels/newChannel"), kept);
}

std::optional<DuplicateChannel> askDuplicateChannel(QWidget* parent, const QString& channel, const QStringList& documents, int own)
{
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("duplicateChannelDialog"));
    dlg.setWindowTitle(QObject::tr("Dupliquer la couche"));
    auto* root = new QHBoxLayout(&dlg);
    auto* left = new QVBoxLayout;
    auto* top = new QGridLayout;
    top->addWidget(new QLabel(QObject::tr("Dupliquer :")), 0, 0);
    top->addWidget(new QLabel(channel), 0, 1);
    auto* name = new QLineEdit(QObject::tr("%1 copie").arg(channel));
    name->setObjectName(QStringLiteral("duplicateChannelName"));
    name->selectAll();
    top->addWidget(new QLabel(QObject::tr("En tant que :")), 1, 0);
    top->addWidget(name, 1, 1);
    left->addLayout(top);
    auto* box = new QGroupBox(QObject::tr("Destination"));
    auto* to = new QGridLayout(box);
    auto* document = new QComboBox;
    document->setObjectName(QStringLiteral("duplicateChannelDocument"));
    document->addItems(documents);
    document->addItem(QObject::tr("Nouveau"));
    document->setCurrentIndex(own);
    to->addWidget(new QLabel(QObject::tr("Document :")), 0, 0);
    to->addWidget(document, 0, 1);
    auto* invert = new QCheckBox(QObject::tr("Inverser", "couche"));
    invert->setObjectName(QStringLiteral("duplicateChannelInvert"));
    to->addWidget(invert, 1, 1);
    left->addWidget(box);
    left->addStretch();
    root->addLayout(left, 1);
    buttons(dlg, root);
    name->setFocus();
    if (dlg.exec() != QDialog::Accepted || name->text().trimmed().isEmpty()) return std::nullopt;
    return DuplicateChannel{name->text().trimmed(), document->currentIndex(), invert->isChecked()};
}

QStringList colorChannelNames(img::ColorMode mode)
{
    switch (mode) {
    case img::ColorMode::Cmyk: return {QObject::tr("Cyan"), QObject::tr("Magenta"), QObject::tr("Jaune"), QObject::tr("Noir")};
    case img::ColorMode::Lab: return {QObject::tr("Clarté"), QStringLiteral("a"), QStringLiteral("b")};
    case img::ColorMode::Rgb: return {QObject::tr("Rouge"), QObject::tr("Vert"), QObject::tr("Bleu")};
    default: return {compositeChannelName(mode)};
    }
}

QString compositeChannelName(img::ColorMode mode)
{
    switch (mode) {
    case img::ColorMode::Cmyk: return QObject::tr("CMJN");
    case img::ColorMode::Lab: return QStringLiteral("Lab");
    case img::ColorMode::Indexed: return QObject::tr("Index");
    case img::ColorMode::Rgb: return QObject::tr("RVB");
    case img::ColorMode::Multichannel: return QObject::tr("Multicouche");
    case img::ColorMode::Bitmap: return QObject::tr("Bitmap"); // PhotoCraft #29001
    default: return QObject::tr("Gris");
    }
}

void fillSourceChannels(QComboBox* box, const img::Document& doc, int layer, SourceList list)
{
    const QSignalBlocker block(box);
    const QVariant chosen = box->currentData();
    const img::ColorMode mode = doc.color.format.mode;
    box->clear();
    if (mode != img::ColorMode::Multichannel) { // ses seules couches sont ses encres
        const QStringList names = colorChannelNames(mode);
        // Un calque sans pixels n'a pas de couleurs à lire : son masque et sa transparence restent (PhotoCraft #14520)
        const bool colorless = list == SourceList::Gray && layer >= 0 && layer < doc.layerCount() && !doc.layer(layer).hasPixels();
        if (!colorless) box->addItem(list == SourceList::Image ? compositeChannelName(mode) : QObject::tr("Gris"), 0);
        for (int k = 0; !colorless && names.size() > 1 && k < names.size(); ++k) box->addItem(names[k], k + 1);
        // Une source en gris n'offre que Gris à Appliquer une image (PhotoCraft)
        // En RVB et en gris, une source Fusionné avec arrière-plan n’a pas de transparence propre (#14521).
        const bool mergedOpaque = list == SourceList::Gray && layer < 0 && doc.hasBackground() &&
                                  (mode == img::ColorMode::Rgb || mode == img::ColorMode::Grayscale);
        // À Appliquer une image en RVB, l'arrière-plan, seul ou fusionné, n'a pas de transparence ; sans arrière-plan ou dans un
        // groupe, la liste reste entière (PhotoCraft #14484)
        const bool opaque = list == SourceList::Image && mode == img::ColorMode::Rgb && doc.hasBackground() &&
                            (layer < 0 || (layer < doc.layerCount() && doc.layer(layer).background));
        if (!mergedOpaque && list != SourceList::Weight && (names.size() > 1 || list == SourceList::Gray)) {
            if (layer >= 0 && layer < doc.layerCount() && doc.layer(layer).mask) box->addItem(QObject::tr("Masque de fusion"), img::kSourceMask);
            if (!opaque) box->addItem(QObject::tr("Transparence"), img::kSourceTransparency);
        }
        if (list == SourceList::Image && names.size() == 1) return;
    }
    if (box->count() > 1 && !doc.channels.empty()) box->insertSeparator(box->count());
    for (size_t k = 0; k < doc.channels.size(); ++k) box->addItem(QString::fromStdString(doc.channels[k].name), img::kSourceAlpha + static_cast<int>(k));
    const bool own = list != SourceList::Gray || layer < 0 || layer >= doc.layerCount() || doc.layer(layer).hasPixels();
    const int initial = own && list == SourceList::Gray && mode == img::ColorMode::Rgb && (layer >= 0 || doc.hasBackground()) ? 1 : 0;
    const int index = chosen.isValid() ? box->findData(chosen) : -1; // sans choix, findData rendrait le filet
    box->setCurrentIndex(index >= 0 ? index : initial);
}

std::optional<MergeChannels> askMergeChannels(QWidget* parent, const QStringList& documents)
{
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("mergeChannels"));
    dlg.setWindowTitle(QObject::tr("Fusionner les couches"));
    auto* root = new QHBoxLayout(&dlg);
    auto* left = new QVBoxLayout;
    auto* form = new QGridLayout;
    auto* mode = new QComboBox;
    mode->setObjectName(QStringLiteral("mergeMode"));
    // Seulement les modes que les documents ouverts peuvent remplir
    for (const auto& [m, name] : {std::pair{img::ColorMode::Rgb, QObject::tr("Couleurs RVB")}, std::pair{img::ColorMode::Cmyk, QObject::tr("Couleurs CMJN")},
                                  std::pair{img::ColorMode::Lab, QObject::tr("Couleurs Lab")}})
        if (img::colorChannels(m) <= documents.size()) mode->addItem(name, static_cast<int>(m));
    form->addWidget(new QLabel(QObject::tr("Mode :")), 0, 0);
    form->addWidget(mode, 0, 1);
    std::array<QLabel*, 4> names{};
    std::array<QComboBox*, 4> picks{};
    for (int k = 0; k < 4; ++k) {
        const auto i = static_cast<size_t>(k);
        form->addWidget(names[i] = new QLabel, k + 1, 0);
        form->addWidget(picks[i] = new QComboBox, k + 1, 1);
        picks[i]->setObjectName(QStringLiteral("mergeChannel%1").arg(k + 1));
        picks[i]->addItems(documents);
        picks[i]->setCurrentIndex(std::min<int>(k, static_cast<int>(documents.size()) - 1));
    }
    left->addLayout(form);
    auto* why = new QLabel;
    why->setWordWrap(true);
    left->addWidget(why);
    left->addStretch();
    root->addLayout(left, 1);
    buttons(dlg, root);
    auto* ok = dlg.findChild<QPushButton*>();
    const auto refresh = [&] {
        const auto m = static_cast<img::ColorMode>(mode->currentData().toInt());
        const int n = mode->count() ? img::colorChannels(m) : 0;
        const QStringList channel = colorChannelNames(m);
        QSet<int> seen;
        for (int k = 0; k < 4; ++k) {
            const auto i = static_cast<size_t>(k);
            names[i]->setVisible(k < n);
            picks[i]->setVisible(k < n);
            if (k < n) {
                names[i]->setText(QObject::tr("%1 :").arg(channel[k]));
                seen.insert(picks[i]->currentIndex());
            }
        }
        why->setText(!n ? QObject::tr("Pas assez de documents en niveaux de gris pour ce mode.") : seen.size() < n ? QObject::tr("Choisissez un document différent pour chaque couche.") : QString());
        ok->setEnabled(n && seen.size() == n);
    };
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dlg, refresh);
    for (QComboBox* c : picks) QObject::connect(c, &QComboBox::currentIndexChanged, &dlg, refresh);
    refresh();
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    MergeChannels out;
    out.mode = static_cast<img::ColorMode>(mode->currentData().toInt());
    for (int k = 0; k < img::colorChannels(out.mode); ++k) out.picks.push_back(picks[static_cast<size_t>(k)]->currentIndex());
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
        const auto show = [&](const QColor& c) {
            const QScopedValueRollback shown(out.color, c);
            paint();
        };
        const QColor c = ColorPickerDialog::getColor(out.color, &dlg, QObject::tr("Sélecteur de couleurs"), show);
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
