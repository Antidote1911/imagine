// Fichier › Nouveau… : la boîte « Nouveau document » de Photoshop. En haut, les catégories (Récents,
// Enregistrés, Photo, Impression, Graphisme et illustration, Web, Mobile, Film et vidéo) ; au centre, leurs
// préréglages ; à droite, les « Détails du préréglage » (nom, largeur, hauteur et unité, orientation, plans de
// travail, résolution, mode colorimétrique, contenu de l'arrière-plan, options avancées) ; Créer et Fermer.
#pragma once

#include "core/color.h"

#include <QColor>
#include <QSize>
#include <QString>

#include <optional>
#include <vector>

class QWidget;

struct DocumentPixelAspect {
    QString key, label;
    double ratio;
    QString name; // celui que l'utilisateur a donné
};

struct NewDocumentDefaults {
    double printResolution = 300;
    double screenResolution = 72;
    std::vector<DocumentPixelAspect> aspects;
    bool printPerCm = false, screenPerCm = false; // unité où ces résolutions se montrent (PhotoCraft #26007)
    bool classic = false; // l'ancienne boîte Nouveau, sur une colonne (PhotoCraft #25926)
    bool inches = false; // règles en pouces, points ou picas : la taille par défaut de l'ancienne boîte est en pouces
};

struct NewDocumentSpec {
    QString name;
    int width = 0, height = 0;
    double resolution = 72; // pixels par pouce
    bool artboard = false;
    QString pixelAspectName;
    double pixelAspect = 1; // largeur d'un pixel pour une hauteur de 1
    std::optional<QColor> background; // rien : transparent (« Calque 1 ») ; sinon le calque Arrière-plan
    img::ColorMode mode = img::ColorMode::Rgb;
    img::SampleType depth = img::SampleType::U8;
    QString profile; // profil choisi (id ou fichier) ; vide : sans profil, donc l'espace de travail ou aucune gestion
};

// backgroundColor : la couleur d'arrière-plan des outils ; clipboard : taille de l'image du presse-papiers
// (préréglage « Presse-papiers » des récents, choisi d'office comme dans Photoshop)
std::optional<NewDocumentSpec> askNewDocument(QWidget* parent, const QString& name, const QColor& backgroundColor,
                                              std::optional<QSize> clipboard, const NewDocumentDefaults& defaults = {});

// Conversions des unités de la boîte (pixels ↔ unité à la résolution donnée, en pixels par pouce) ; unités :
// 0 pixels, 1 pouces, 2 centimètres, 3 millimètres, 4 points, 5 picas
double pixelsToUnit(double px, int unit, double ppi);
int unitToPixels(double value, int unit, double ppi);
