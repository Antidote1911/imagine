// Boîtes de dialogue des menus Image et Calque : Taille de l'image, Taille de la zone de travail, Rogner,
// Rotation de la zone de travail, Verrouiller les calques.
// Mêmes réglages et même ordre que dans Photoshop ; ceux qui ne sont pas faits sont présents et grisés.
#pragma once

#include <QString>

#include "core/blend.h"

#include "core/geometry.h"

#include <QRect>

#include <optional>

class QWidget;

struct ImageSizeChoice {
    int width, height;
    img::Resample method;
};
std::optional<ImageSizeChoice> askImageSize(QWidget* parent, int width, int height, int maxSide);

// Renvoie le nouveau rectangle du document, dans les coordonnées du document actuel.
// Couleur d'extension de la zone de travail, dans l'ordre de Photoshop.
enum class CanvasColor { Foreground, Background, White, Black, Gray, Other };
struct CanvasChoice {
    QRect rect; // le nouveau document dans l'ancien
    CanvasColor color = CanvasColor::Background;
};
// hasBackground : la couleur ne sert qu'au calque Arrière-plan ; sans lui, elle est grisée.
std::optional<CanvasChoice> askCanvasSize(QWidget* parent, int width, int height, int maxSide, bool hasBackground);

struct TrimChoice {
    img::TrimBasis basis;
    img::TrimSides sides;
};
std::optional<TrimChoice> askTrim(QWidget* parent);

// Image › Rotation de l'image › Paramétrée : angle en degrés, positif dans le sens horaire.
std::optional<double> askRotation(QWidget* parent);

// Calque › Verrouiller les calques : verrous cochés (bits de img::Lock).
std::optional<uint8_t> askLocks(QWidget* parent, uint8_t current);

// Calque › Nouveau › Groupe… et Groupe d'après des calques… : nom, mode et opacité.
struct GroupChoice {
    QString name;
    img::BlendMode mode = img::BlendMode::PassThrough;
    int opacity = 100;
};
std::optional<GroupChoice> askNewGroup(QWidget* parent, const QString& name, bool fromLayers);
// Calque › Nouveau › Calque d'après l'arrière-plan… : la boîte « Nouveau calque » (nom, couleur, mode, opacité).
std::optional<GroupChoice> askNewLayer(QWidget* parent, const QString& name);

// Supprimer un groupe : true pour le groupe et son contenu, false pour le groupe seul.
std::optional<bool> askDeleteGroup(QWidget* parent);
