// Paramètres prédéfinis de Courbes PhotoCraft (.pcrv) et Photoshop (.acv, .amp).
#pragma once

#include "core/adjust.h"

#include <QByteArray>
#include <QString>

#include <functional>
#include <optional>

class QComboBox;
class QWidget;

namespace curvepresets {

struct Preset {
    QString name;
    img::Adjustment adjustment;
};

std::optional<Preset> decode(const QByteArray& data, const QString& fallback);
QByteArray encode(const Preset& preset);
// Les bits correspondent aux entrées du sélecteur de couche (0 pour la composite).
std::optional<img::Adjustment> adapt(const img::Adjustment& curves, img::Adjustment::ToneSpace space, unsigned channels);

// La ligne Paramètre prédéfini et le menu de la roue dentée.
void populate(QWidget* row, QComboBox* channels, std::function<img::Adjustment()> current, std::function<void(const img::Adjustment&)> apply);
void edited(QWidget* controls);

} // namespace curvepresets
