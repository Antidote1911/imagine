// Boîtes de la couleur : Image › Mode (Bitmap, Bichromie, Couleurs indexées, Table des couleurs), Edition › Couleurs…,
// Attribuer un profil…, Convertir en profil…, Affichage › Format d'épreuve › Personnalisé… et Options d'aperçu 32 bits…,
// Fichier › Automatisation › Changement de mode conditionnel… Mêmes réglages et mêmes valeurs que PhotoCraft.
#pragma once

#include "core/colormanage.h"
#include "core/colormode.h"

#include <QImage>
#include <QString>

#include <functional>
#include <optional>
#include <vector>

class QComboBox;
class QWidget;
class Session;

namespace colorui {

// « RVB », « Niveaux de gris »… : barre de titre et menus
QString modeName(img::ColorMode m);
// « RVB/8 », « CMJN/16 », « Index », « Bitmap » (onglet et barre d'état)
QString modeAndDepth(const img::DocumentColor& c);

// Profils ICC du système et de l'utilisateur, par description
struct InstalledProfile {
    QString path, description;
    img::IccSpace space;
    bool output = false; // profil de sortie : une imprimante, un papier
};
const std::vector<InstalledProfile>& installedProfiles();
// « Charger… » : copie un profil RVB, CMJN ou gris dans le dossier des profils d'Imagine et le rend ; un profil identique, fourni
// ou installé, sert à sa place (PhotoCraft #21029, #28211). Rien, avec la raison, s'il est refusé
std::optional<InstalledProfile> loadProfile(const QString& path, QString& error);
QString profileLabel(const QString& spec); // la description d'un profil intégré ou d'un fichier
// Ajoute les profils intégrés (ids) puis ceux du système acceptés par fits ; la donnée est ce que resolveProfile prend
void addProfiles(QComboBox* box, const std::vector<std::string>& ids, const std::function<bool(const InstalledProfile&)>& fits);
std::vector<std::string> builtinsOf(img::IccSpace space);

// Réglages de Couleurs… gardés par l'application ; load les pose dans img::colorSettings()
void loadSettings();
void saveSettings();
// Un profil de travail sur un partage réseau éteint attend sa réponse : ceux qui attendent encore, et la prise en compte de
// ceux qui répondent enfin (vrai si un réglage a changé)
QStringList awaitedProfiles();
bool settleSettings();
// Ce qui écrit des pixels ou un profil d'après un profil de travail muet attend son fichier : le profil de départ qui le remplace
// ne finit pas dans le résultat (PhotoCraft await_working, await_untagged). awaitUntagged : pour un document sans profil
void awaitWorking(img::ColorMode mode);
void awaitUntagged(const img::DocumentColor& c);

// Couleurs du document vers celles de l'écran, pour une vignette
void toScreen(const img::DocumentColor& c, QImage& image);

// Boîtes qui convertissent le document : l'aperçu se fait sur le document, OK garde un état d'historique
struct SwatchColors {
    img::Rgba8 foreground, background;
};
bool runIndexed(QWidget* parent, Session* s, const SwatchColors& colors);
bool runColorTable(QWidget* parent, Session* s);
// current : le motif courant, d'où part « Motif personnalisé »
bool runBitmap(QWidget* parent, Session* s, const img::Pattern& current);
bool runDuotone(QWidget* parent, Session* s);
bool runAssignProfile(QWidget* parent, Session* s);
bool runConvertProfile(QWidget* parent, Session* s);

// Boîtes de réglages ; vide si l'utilisateur annule
std::optional<img::ColorSettings> askColorSettings(QWidget* parent);
std::optional<img::ProofSetup> askProofSetup(QWidget* parent, const img::ProofSetup& now);
std::optional<img::HdrPreview> askHdrPreview(QWidget* parent, const img::HdrPreview& now);
struct ConditionalMode {
    std::vector<img::ColorMode> sources;
    img::ColorMode target = img::ColorMode::Rgb;
};
std::optional<ConditionalMode> askConditionalMode(QWidget* parent);
void keepConditionalMode(const ConditionalMode& m); // un document vient d'être converti : la boîte se rouvre ainsi

// Profil manquant ou différent de l'espace de travail à l'ouverture ; faux si l'utilisateur annule. modified : la réponse
// change le document, à enregistrer (attribuer l'espace de travail, ou convertir quand la règle est de garder les profils)
void openQuietly(img::Document& doc); // applique les règles de Couleurs… sans rien demander
bool askOpenProfile(QWidget* parent, const QString& name, img::Document& doc, bool* modified = nullptr);

// Coller entre deux documents du même mode aux profils différents, « Demander lors du collage » cochée : convertir les
// couleurs ou garder leurs valeurs. Usual : rien à demander, le collage suit sa règle ; vide si l'utilisateur annule
enum class PasteColors : uint8_t { Usual, Convert, Keep };
std::optional<PasteColors> askPasteProfile(QWidget* parent, const img::DocumentColor& from, const img::DocumentColor& to);

// Fichier .act (palette de 256 couleurs, 768 ou 772 octets), .aco ou .pal (texte JASC ou RIFF) ; vide s'il est illisible
std::optional<img::ColorTable> readTable(const QByteArray& bytes, const QString& suffix);
QByteArray writeAct(const img::ColorTable& table);

} // namespace colorui
