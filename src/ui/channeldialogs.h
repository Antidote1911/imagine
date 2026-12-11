// Boîtes des couches, comme dans Photoshop : Sélection › Mémoriser la sélection…, Sélection › Récupérer la
// sélection…, et Options de couche (double-clic sur la vignette d'une couche alpha).
#pragma once

#include "core/channels.h"
#include "core/mask.h"

#include <QColor>
#include <QString>
#include <QStringList>

#include <optional>

class QWidget;

struct SaveSelection {
    int into = -1; // −1 : nouvelle couche
    QString name;
    img::Mask::Op op = img::Mask::Op::Replace; // couche existante : Remplacer, Ajouter, Soustraire, Intersection
};
std::optional<SaveSelection> askSaveSelection(QWidget* parent, const QStringList& channels, const QString& defaultName);

// Sources : les couches alpha, puis « <calque> Transparence » et, s'il en a un, « <calque> Masque »
struct LoadSelection {
    int source = 0; // index dans la liste des sources
    bool invert = false;
    img::Mask::Op op = img::Mask::Op::Replace;
};
std::optional<LoadSelection> askLoadSelection(QWidget* parent, const QStringList& sources, bool hasSelection);

std::optional<img::AlphaChannel> askChannelOptions(QWidget* parent, const img::AlphaChannel& start);

// Options d'affichage du masque de fusion (menu du clic droit sur sa vignette) : couleur et opacité (%) de la
// surimpression
struct MaskDisplay {
    QColor color;
    int opacity = 50;
};
std::optional<MaskDisplay> askMaskDisplayOptions(QWidget* parent, const MaskDisplay& start);
