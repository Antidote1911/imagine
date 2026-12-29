// Boîtes de dialogue des repères : Nouveau repère, Nouvelle disposition de repères, Modifier les repères
// sélectionnés, dans la disposition de Photoshop
#pragma once

#include "core/document.h"
#include "core/guides.h"

#include <QColor>

#include <functional>
#include <optional>

class QWidget;

// Le document dont les repères se mesurent
struct GuidePage {
    double width = 1, height = 1, dpi = 72;
    int unit = 0;                    // celle des règles, où les champs s'affichent
    double boardWidth = 0, boardHeight = 0; // le premier plan de travail choisi ; 0 : aucun
};

// Nouveau repère… : orientation, position (pixels), couleur (Personnalisée : la couleur des préférences)
std::optional<img::Guide> askNewGuide(QWidget* parent, const QColor& preferenceColor, const GuidePage& page);
// Nouvelle disposition de repères… ; preview reçoit la disposition à chaque changement tant que « Aperçu » est
// cochée (rien : std::nullopt)
std::optional<img::GuideLayout> askGuideLayout(QWidget* parent, const std::function<void(const std::optional<img::GuideLayout>&)>& preview, const GuidePage& page,
                                               const QColor& preferenceColor);
// Modifier les repères sélectionnés : un seul repère, sa position et sa couleur ; plusieurs, leur couleur
struct GuideEdit {
    std::optional<double> position;
    std::optional<img::Rgba8> color; // vide : la couleur des préférences
};
std::optional<GuideEdit> askEditGuides(QWidget* parent, const std::vector<img::Guide>& guides, const QColor& preferenceColor, const GuidePage& page);
