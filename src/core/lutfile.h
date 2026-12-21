// Tables 3D de Correspondance de couleurs (Image › Réglages) : fichiers .cube (Adobe, Resolve), .3dl (Autodesk
// Lustre, Flame) et .look (XML de SpeedGrade), et les looks intégrés de PhotoCraft (calculés, CC0). Portage de
// craft_cms::lutfile (PhotoCraft).
//
// Toute table devient un LutFile : size³ triplets RVB dans 0..1, le rouge variant le plus vite
// (((b·size + g)·size + r)·3).
#pragma once

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace img {

struct LutFile {
    std::string title; // titre du fichier, vide s'il n'en a pas
    int size = 0;      // points par axe
    std::vector<float> data;
    // Domaine d'entrée (DOMAIN_MIN / DOMAIN_MAX, LUT_3D_INPUT_RANGE) : une entrée c lit la table en
    // (c - min) / (max - min). [0, 1] par défaut ; la Correspondance de couleurs refuse un autre domaine.
    std::array<float, 3> domainMin{0, 0, 0}, domainMax{1, 1, 1};
    bool domainIsDefault() const;
    bool operator==(const LutFile&) const = default;
};

// Plus grande arête acceptée (64³ est le maximum pratique de Photoshop ; 129 laisse de la marge)
constexpr int kLutMaxSize = 129;
// Distingue les sorties 12 bits très sombres d'une table normalisée dont le maximum vaut 1.
constexpr std::string_view kThreeDl12BitHeader = "# 3DL - 12 bits (0-4095)";

class IccProfile;
enum class LutFormat { Cube, ThreeDl, Look, Abstract, DeviceLink };
constexpr bool isLookupProfile(LutFormat f) { return f == LutFormat::Abstract || f == LutFormat::DeviceLink; }
constexpr int kLookupProfileLimit = 64 * 1024 * 1024;

// La transformation ICC exacte est partagée entre les rendus, sans cache de pixel mutable.
struct LookupProfile {
    std::shared_ptr<const IccProfile> space;
    std::function<void(const float*, float*)> apply;
    std::optional<LutFile> fallback() const;
};
std::shared_ptr<const LookupProfile> openLookupProfile(LutFormat format, std::string_view bytes, const IccProfile* space, std::string* error);

// Le format d'après l'extension du nom, sinon d'après le contenu (du XML : .look ; sinon .cube)
LutFormat detectLutFormat(std::string_view fileName, std::string_view bytes);
bool is3dCube(std::string_view bytes);
// L'extension, sans le point : « cube », « 3dl », « look », « icc »
const char* lutFormatExtension(LutFormat format);

// Le texte d'un fichier : UTF-16 avec indicateur d'ordre des octets (Photoshop lit de tels .look), sinon UTF-8 (son
// indicateur est retiré)
std::string decodeLutText(std::string_view bytes);

// Lit une table, au format tiré du nom (repli : d'après le contenu), ou au format donné. Rend le message d'erreur
// sinon.
std::optional<LutFile> parseLutFile(std::string_view fileName, std::string_view bytes, std::string* error = nullptr);
std::optional<LutFile> parseLutAs(LutFormat format, std::string_view bytes, std::string* error = nullptr, const IccProfile* space = nullptr);

// .cube : une table 1D (LUT_1D_SIZE) est étalée sur une table 33³, et refusée si cette cuisson la décale de plus de
// deux niveaux 8 bits (#8913)
std::optional<LutFile> parseCubeLut(std::string_view text, std::string* error = nullptr);

// Échelle d'un .3dl sans profondeur de sortie déclarée : Standard (celle de Photoshop, nombres flottants compris,
// 12 bits au moins sans en-tête), ou entiers sur 8, 10, 12 ou 16 bits d'après le maximum
enum class ThreeDlScale { Standard, Integer };
// .3dl de Lustre : magique 3DMESH et ligne « Mesh <bits d'entrée> <bits de sortie> » facultatives, une ligne de
// mise en forme facultative, puis des lignes RVB entières, le bleu variant le plus vite. Mesh donne l'arête
// (2^bits + 1) et la plage de sortie (#9073, #9078) ; sans lui, l'arête est la racine cubique du nombre de lignes
// et la plage se déduit du maximum (#9121). Une mise en forme qui n'est pas la rampe régulière s'applique avant
// la table, comme dans Photoshop (#8982).
std::optional<LutFile> parse3dl(std::string_view text, std::string* error = nullptr, ThreeDlScale scale = ThreeDlScale::Standard);
// .look de SpeedGrade : <size> et <data>, chaîne hexadécimale de flottants 32 bits petit-boutistes RVB (ou RVBA)
std::optional<LutFile> parseLook(std::string_view text, std::string* error = nullptr);

// Écrit un .cube (ce que Photoshop range dans un calque Correspondance de couleurs)
std::string writeCube(const LutFile& lut);

// Table échantillonnée de f sur une grille size³ (2 à kLutMaxSize), sorties ramenées dans 0..1
std::optional<LutFile> lutFromFn(const std::string& title, int size, const std::function<std::array<float, 3>(std::array<float, 3>)>& f);
std::optional<LutFile> identityLut(int size);
// Lecture trilinéaire de rgb (0..1)
std::array<float, 3> lutSampleTrilinear(const LutFile& lut, std::array<float, 3> rgb);

// Looks intégrés (calculés, CC0) : identifiant et titre (celui de PhotoCraft, rangé dans le calque et le PSD)
struct BuiltinLook {
    const char* id;
    const char* label;
};
extern const std::array<BuiltinLook, 8> kBuiltinLooks;
// Un look intégré (33³) d'après son identifiant
std::optional<LutFile> builtinLook(std::string_view id);
// Le look intégré dont le titre est label, ou nullptr
const BuiltinLook* builtinLookByLabel(std::string_view label);

// Les fichiers .cube, .3dl et .look du dossier (nom, chemin), triés par nom sans tenir compte de la casse. Un
// dossier illisible ne donne rien ; fichiers cachés, sous-dossiers et fichiers trop gros (plus de 64 Mo) sont
// laissés ; un lien vers une table est gardé ; 500 fichiers au plus.
std::vector<std::pair<std::string, std::string>> listLutFolder(const std::string& dir);

} // namespace img
