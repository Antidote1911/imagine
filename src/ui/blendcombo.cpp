#include "blendcombo.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QStandardItemModel>

#include <algorithm>

void fillBlendModes(QComboBox* combo, bool behind, bool clear)
{
    using BM = img::BlendMode;
    const auto mode = [combo](const char* name, BM m) { combo->addItem(QCoreApplication::translate("BlendModes", name), static_cast<int>(m)); };
    // Ordre et groupes du menu de Photoshop
    mode(QT_TRANSLATE_NOOP("BlendModes", "Normal"), BM::Normal);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Fondu"), BM::Dissolve);
    if (behind) mode(QT_TRANSLATE_NOOP("BlendModes", "Derrière"), BM::Behind);
    if (clear) mode(QT_TRANSLATE_NOOP("BlendModes", "Effacer"), BM::Clear);
    combo->insertSeparator(combo->count());
    mode(QT_TRANSLATE_NOOP("BlendModes", "Obscurcir"), BM::Darken);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Produit"), BM::Multiply);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Densité couleur +"), BM::ColorBurn);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Densité linéaire +"), BM::LinearBurn);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Couleur plus foncée"), BM::DarkerColor);
    combo->insertSeparator(combo->count());
    mode(QT_TRANSLATE_NOOP("BlendModes", "Eclaircir"), BM::Lighten);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Superposition"), BM::Screen);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Densité couleur -"), BM::ColorDodge);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Densité linéaire - (Ajout)"), BM::Add);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Couleur plus claire"), BM::LighterColor);
    combo->insertSeparator(combo->count());
    mode(QT_TRANSLATE_NOOP("BlendModes", "Incrustation"), BM::Overlay);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Lumière tamisée"), BM::SoftLight);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Lumière crue"), BM::HardLight);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Lumière vive"), BM::VividLight);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Lumière linéaire"), BM::LinearLight);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Lumière ponctuelle"), BM::PinLight);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Mélange maximal"), BM::HardMix);
    combo->insertSeparator(combo->count());
    mode(QT_TRANSLATE_NOOP("BlendModes", "Différence"), BM::Difference);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Exclusion"), BM::Exclusion);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Soustraction"), BM::Subtract);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Division"), BM::Divide);
    combo->insertSeparator(combo->count());
    mode(QT_TRANSLATE_NOOP("BlendModes", "Teinte"), BM::Hue);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Saturation"), BM::Saturation);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Couleur"), BM::Color);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Luminosité"), BM::Luminosity);
}

void setPassThroughOffered(QComboBox* combo, bool offered)
{
    const int at = combo->findData(static_cast<int>(img::BlendMode::PassThrough));
    if (offered && at < 0) combo->insertItem(0, QCoreApplication::translate("BlendModes", "Passe-transmission"), static_cast<int>(img::BlendMode::PassThrough));
    else if (!offered && at >= 0) combo->removeItem(at);
}

img::BlendMode usableMode(img::BlendMode mode, bool transparency, bool colour)
{
    const bool needsTransparency = mode == img::BlendMode::Behind || mode == img::BlendMode::Clear;
    if ((!transparency && needsTransparency) || (!colour && img::needsColorOrTransparency(mode))) return img::BlendMode::Normal;
    return mode;
}

void setPaintModesEnabled(QComboBox* combo, bool transparency, bool colour)
{
    auto* model = qobject_cast<QStandardItemModel*>(combo->model());
    if (!model) return;
    for (int i = 0; i < combo->count(); ++i) {
        if (!combo->itemData(i).isValid()) continue; // séparateur
        const auto m = static_cast<img::BlendMode>(combo->itemData(i).toInt());
        if (QStandardItem* item = model->item(i)) item->setEnabled(usableMode(m, transparency, colour) == m);
    }
}

void greyBlendModes(QComboBox* combo, const std::vector<img::BlendMode>& modes)
{
    auto* model = qobject_cast<QStandardItemModel*>(combo->model());
    if (!model) return;
    for (const img::BlendMode m : modes)
        if (QStandardItem* item = model->item(combo->findData(static_cast<int>(m)))) item->setEnabled(false);
    if (std::find(modes.begin(), modes.end(), blendModeOf(combo)) != modes.end()) selectBlendMode(combo, img::BlendMode::Normal);
}

img::BlendMode blendModeOf(const QComboBox* combo)
{
    return static_cast<img::BlendMode>(combo->currentData().toInt());
}

void selectBlendMode(QComboBox* combo, img::BlendMode mode)
{
    combo->setCurrentIndex(combo->findData(static_cast<int>(mode)));
}
