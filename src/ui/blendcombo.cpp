#include "blendcombo.h"

#include <QComboBox>
#include <QCoreApplication>

void fillBlendModes(QComboBox* combo)
{
    using BM = img::BlendMode;
    const auto mode = [combo](const char* name, BM m) { combo->addItem(QCoreApplication::translate("BlendModes", name), static_cast<int>(m)); };
    mode(QT_TRANSLATE_NOOP("BlendModes", "Normal"), BM::Normal);
    combo->insertSeparator(combo->count());
    mode(QT_TRANSLATE_NOOP("BlendModes", "Obscurcir"), BM::Darken);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Produit"), BM::Multiply);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Densité couleur +"), BM::ColorBurn);
    combo->insertSeparator(combo->count());
    mode(QT_TRANSLATE_NOOP("BlendModes", "Eclaircir"), BM::Lighten);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Superposition"), BM::Screen);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Densité couleur -"), BM::ColorDodge);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Densité linéaire - (Ajout)"), BM::Add);
    combo->insertSeparator(combo->count());
    mode(QT_TRANSLATE_NOOP("BlendModes", "Incrustation"), BM::Overlay);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Lumière tamisée"), BM::SoftLight);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Lumière crue"), BM::HardLight);
    combo->insertSeparator(combo->count());
    mode(QT_TRANSLATE_NOOP("BlendModes", "Différence"), BM::Difference);
    mode(QT_TRANSLATE_NOOP("BlendModes", "Exclusion"), BM::Exclusion);
}

void setPassThroughOffered(QComboBox* combo, bool offered)
{
    const int at = combo->findData(static_cast<int>(img::BlendMode::PassThrough));
    if (offered && at < 0) combo->insertItem(0, QCoreApplication::translate("BlendModes", "Passe-transmission"), static_cast<int>(img::BlendMode::PassThrough));
    else if (!offered && at >= 0) combo->removeItem(at);
}

img::BlendMode blendModeOf(const QComboBox* combo)
{
    return static_cast<img::BlendMode>(combo->currentData().toInt());
}

void selectBlendMode(QComboBox* combo, img::BlendMode mode)
{
    combo->setCurrentIndex(combo->findData(static_cast<int>(mode)));
}
