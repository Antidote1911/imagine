// Filtre › Galerie de filtres… : l'espace de travail de Photoshop, sur toute la fenêtre. À gauche l'aperçu (zoom en bas), au milieu les six
// dossiers de filtres avec leurs vignettes, à droite OK et Annuler, la liste de tous les filtres, les réglages du
// filtre choisi et la pile des calques d'effet (œil, nouveau calque d'effet, supprimer).
#pragma once

#include "filterdialogs.h"

#include <QColor>
#include <QString>

class QWidget;
class Session;
namespace img::psd { struct PendingGallery; }

// Demande les textures manquantes avant de remplacer un filtre PSD lié.
bool chooseGalleryTextures(QWidget* parent, img::psd::PendingGallery& pending);

std::optional<FilterFn> recordedFilterGallery(const std::vector<std::string>& values, img::Rect docBounds);
std::optional<LastFilter> runFilterGallery(QWidget* parent, Session* session, const QColor& foreground, const QColor& background, int initialFilter = -1);

// Noms français (interface) d'un filtre de la galerie et d'un dossier
QString galleryFilterName(int filter);
QString galleryCategoryName(int category);
