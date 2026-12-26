// Boîtes des couches, comme dans Photoshop : Sélection › Mémoriser la sélection…, Sélection › Récupérer la
// sélection…, et Options de couche (double-clic sur la vignette d'une couche alpha).
#pragma once

#include "core/applyimage.h"
#include "core/channels.h"
#include "core/mask.h"

#include <QColor>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

class QComboBox;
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
// Nouvelle couche… (menu du panneau, Alt + clic sur « Créer une couche ») : nom, La couleur indique (zones masquées
// ou sélectionnées), couleur et opacité (PhotoCraft #11451)
std::optional<img::AlphaChannel> askNewChannel(QWidget* parent, const img::AlphaChannel& start);
// Une nouvelle couche alpha, par le bouton comme par la boîte, prend La couleur indique, la couleur et l'opacité validées en
// dernier dans Nouvelle couche ou les Options d'une couche alpha, d'un document et d'un lancement à l'autre (PhotoCraft #27561)
img::AlphaChannel newChannelStart(const QString& name);
void rememberNewChannel(const img::AlphaChannel& confirmed);
// Nouvelle couche de ton direct… : le nom, la couleur et la densité de l'encre
std::optional<img::AlphaChannel> askNewSpotChannel(QWidget* parent, const img::AlphaChannel& start);

// Dupliquer la couche… : le nom, Inverser et la destination, index dans documents ou leur nombre pour Nouveau. own : le
// document d'origine, proposé
struct DuplicateChannel {
    QString name;
    int document = 0;
    bool invert = false;
};
std::optional<DuplicateChannel> askDuplicateChannel(QWidget* parent, const QString& channel, const QStringList& documents, int own);

// Noms des couches de couleur d'un mode (RVB, CMJN, Lab ; un seul nom pour les autres), et de la couche composite
QStringList colorChannelNames(img::ColorMode mode);
// Couches d'une source (Appliquer une image, Opérations et leur « Masque… »), chacune avec son numéro de core/applyimage.h ;
// garde la couche choisie si elle existe encore. layer −1 : Fusionné
enum class SourceList { Image, Gray, Weight }; // Image : la composite en couleurs ; Gray : en gris ; Weight : sans la transparence
void fillSourceChannels(QComboBox* box, const img::Document& doc, int layer, SourceList list);
QString compositeChannelName(img::ColorMode mode);

// Fusionner les couches… : le mode, et le document en niveaux de gris de chaque couche (index dans documents)
struct MergeChannels {
    img::ColorMode mode = img::ColorMode::Rgb;
    std::vector<int> picks;
};
std::optional<MergeChannels> askMergeChannels(QWidget* parent, const QStringList& documents);

// Options d'affichage du masque de fusion (menu du clic droit sur sa vignette) : couleur et opacité (%) de la
// surimpression
struct MaskDisplay {
    QColor color;
    int opacity = 50;
};
std::optional<MaskDisplay> askMaskDisplayOptions(QWidget* parent, const MaskDisplay& start);
