// Boîtes de dialogue des menus Image et Calque : Taille de l'image, Taille de la zone de travail, Rogner,
// Rotation de la zone de travail, Verrouiller les calques.
// Mêmes réglages et même ordre que dans Photoshop ; ceux qui ne sont pas faits sont présents et grisés.
#pragma once

#include <QString>

#include "core/blend.h"

#include "core/geometry.h"
#include "core/layer.h"
#include "core/psd/atn.h"

#include <QRect>

#include <optional>

class QWidget;
struct Preferences;

struct ImageSizeChoice {
    int width, height;
    img::Resample method;
    double resolution; // pixels par pouce
    bool scaleStyles;  // « Mettre à l'échelle les styles »
    img::atn::ImageSize asked; // tel que demandé, pour rejouer l'étape sur un autre document
};
// given : réglages d'une étape d'action, montrés à l'ouverture
std::optional<ImageSizeChoice> askImageSize(QWidget* parent, const img::Document& doc, const Preferences& prefs, const std::optional<img::atn::ImageSize>& given = {});

// Renvoie le nouveau rectangle du document, dans les coordonnées du document actuel.
// Couleur d'extension de la zone de travail, dans l'ordre de Photoshop.
enum class CanvasColor { Foreground, Background, White, Black, Gray, Other };
struct CanvasChoice {
    QRect rect; // le nouveau document dans l'ancien
    CanvasColor color = CanvasColor::Background;
    img::atn::CanvasSize asked{}; // tel que demandé ; « Autre… » : custom reste à remplir
};
std::optional<CanvasChoice> askCanvasSize(QWidget* parent, const img::Document& doc, const Preferences& prefs, const std::optional<img::atn::CanvasSize>& given = {});

struct TrimChoice {
    img::TrimBasis basis;
    img::TrimSides sides;
};
// transparentOff : un Arrière-plan affiché couvre l'image, Pixels transparents est grisé (PhotoCraft #26687)
std::optional<TrimChoice> askTrim(QWidget* parent, bool transparentOff = false);

// Image › Rotation de l'image › Paramétrée : angle en degrés, positif dans le sens horaire.
std::optional<double> askRotation(QWidget* parent, double angle = 0); // angle proposé, horaire

// La boîte montre les verrous du calque sélectionné le plus haut ; les cinq cases rendues valent pour tous (PhotoCraft #30761).
std::optional<uint8_t> askLocks(QWidget* parent, const img::Document& doc);

// Boîtes de Sélection › Modifier : une valeur en pixels, et pour certaines la case « Appliquer l'effet aux
// limites de la zone de travail ».
struct ModifyChoice {
    double value = 1;
    bool atCanvasBounds = false;
};
// Avertissement de Photoshop quand un contour progressif ne laisse aucun pixel sélectionné à plus de 50 % (la
// sélection est gardée, mais son contour n'est pas visible).
void warnIfOutlineHidden(QWidget* parent, const img::Mask& selection, bool includeEmpty = false);
std::optional<ModifyChoice> askSelectionModify(QWidget* parent, const QString& title, const QString& label, double min, double max, int decimals,
                                               ModifyChoice current, bool boundsOption);

// Calque › Nouveau › Groupe… et Groupe d'après des calques… : nom, mode et opacité.
struct GroupChoice {
    QString name;
    img::BlendMode mode = img::BlendMode::PassThrough;
    int opacity = 100;
    int color = 0;                     // couleur du calque (layercolors.h)
    bool clip = false;                 // « Utiliser le calque précédent pour créer un masque d'écrêtage »
    std::optional<img::Rgba8> neutral; // « Remplir avec une couleur neutre » coché : cette couleur
};
// Couleur neutre d'un mode (celle qui ne change rien), et son nom ; rien pour les modes qui n'en ont pas
std::optional<std::pair<img::Rgba8, QString>> neutralColor(img::BlendMode mode);
std::optional<GroupChoice> askNewGroup(QWidget* parent, const QString& name, bool fromLayers, img::PixelFormat format = {});

// Calque › Nouveau › Plan de travail… et Plan de travail d'après des calques… : nom, taille prédéfinie, largeur,
// hauteur et fond du plan (réglages de PhotoCraft)
struct ArtboardChoice {
    QString name;
    int width = 0, height = 0;
    img::Artboard board; // le fond
};
std::optional<ArtboardChoice> askArtboard(QWidget* parent, const QString& title, const QString& name, QSize size, double ppi);
// Calque › Nouveau › Cadre d'après des calques… et Convertir en cadre : « Ajouter un cadre au calque », nom, largeur et
// hauteur (4 à 32 000 px, comme PhotoCraft)
struct FrameChoice {
    QString name;
    double width = 0, height = 0;
};
// ppi : la résolution du document, pour une taille tapée en pouces ou en centimètres
// ownSize : une largeur ou une hauteur laissée telle que la boîte l'a proposée revient à 0, et une étape d'action ne la
// garde pas (Convertir en cadre, PhotoCraft #19453)
std::optional<FrameChoice> askFrame(QWidget* parent, const QString& name, QSizeF size, double ppi, bool ownSize = false);
// Calque › Nouveau › Calque d'après l'arrière-plan… : la boîte « Nouveau calque » (nom, couleur, mode, opacité).
// format : celui du document, dont les modes refusés sont grisés.
// full : 1 avec « Utiliser le calque précédent pour créer un masque d'écrêtage » (calques de réglage et de
// remplissage) ; 2 la boîte de Calque › Nouveau › Calque… (masque d'écrêtage, couleur neutre)
// given : réglages d'une étape d'action (nom vide : celui proposé)
std::optional<GroupChoice> askNewLayer(QWidget* parent, const QString& name, int full = 0, img::PixelFormat format = {}, const GroupChoice* given = nullptr);

// Supprimer un groupe : true pour le groupe et son contenu, false pour le groupe seul.
std::optional<bool> askDeleteGroup(QWidget* parent);
// La question de la corbeille pour les calques choisis
bool askDeleteLayers(QWidget* parent, const img::Document& doc);
// La question de Calque › Supprimer choisi dans un menu, avec son « Ne plus afficher » (PhotoCraft #30494) ; la corbeille et les
// touches ne la lisent pas
bool askMenuDelete(QWidget* parent, const QString& question);
void watchMenuPicks();
bool pickedInMenu(); // la commande en cours vient d'une ligne de menu, pas d'une touche ni d'une action
