// Modules externes WebAssembly : l'interface de PhotoCraft (ABI v1, ../photocraft/docs/plugins.md), pour qu'un
// même fichier .wasm marche dans les deux logiciels. Les filtres Filter Factory (.8bf autonomes, réglages .afs) passent
// par le même registre : leurs formules sont interprétées (core/filterfactory.h), jamais leur code exécuté.
//
// Un module est exécuté par WAMR (interpréteur) dans un bac à sable : aucun import (ni WASI, ni fichiers, ni
// réseau, ni horloge), budget d'instructions, mémoire plafonnée, pile limitée, instance neuve par bande. Toute
// erreur (module mal formé, piège, budget épuisé, manifeste invalide, code d'erreur) devient une Error ; le
// document n'est alors pas modifié.
#pragma once

#include "filter.h"
#include "filterfactory.h"
#include "json.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace img::plugin {

constexpr int kAbiVersion = 1;
constexpr size_t kMaxManifestBytes = 64 * 1024;
constexpr int kMaxOverlap = 256;
constexpr int kMaxParams = 64;

struct Limits {
    size_t maxModuleBytes = 32u << 20;
    size_t maxMemoryBytes = 512u << 20;      // mémoire linéaire d'une instance
    size_t maxTotalMemoryBytes = 2048u << 20; // toutes les instances d'une exécution (bandes en parallèle)
    int bandSize = 256;                      // côté d'une bande (pixels, sans les marges)
    uint64_t fuelBase = 50'000'000;          // instructions par appel…
    uint64_t fuelPerSample = 4'000;          // … plus tant par échantillon pour pc_filter
    uint32_t stackBytes = 256 * 1024;        // pile de l'interpréteur (profondeur d'appel)
    int wallTimeMs = 60'000;                 // durée d'une exécution (toutes les bandes)
};

struct Error {
    enum class Kind { Module, Abi, Manifest, Trap, Limit, Params, Failed, NotFound, Io };
    Kind kind = Kind::Failed;
    std::string message;
    std::string text() const; // message complet, traduit, pour l'interface
};

struct ParamSpec {
    enum class Type { Number, Int, Bool, Choice };
    std::string name;
    Type type = Type::Number;
    double min = 0, max = 0, def = 0; // Number, Int
    bool pixels = false;              // unit: "px" (longueur en pixels du document)
    bool boolDefault = false;
    std::vector<std::string> options; // Choice
    std::string choiceDefault;        // Choice : vide → la première option
    std::optional<std::string> label; // texte de la boîte (Filter Factory) ; sans lui, tiré du nom
    std::string section; // onglet facultatif, sinon commande commune à tous les onglets
};

struct Manifest {
    std::string id, name, version, author, description;
    std::vector<ParamSpec> params; // dans l'ordre de la boîte
    int overlap = 0;
    bool layerCopy = false; // extension Imagine : conserver le calque source
    bool canvasArea = false; // area: "canvas" (sinon "content")
    struct Preset {
        std::string name;
        json::Value values;
    };
    std::vector<Preset> presets;

    static std::optional<Manifest> parse(std::string_view text, Error* error);
    // Aperçu sur une copie réduite (règle de PhotoCraft) : la réduction permise la plus proche de wanted (0 à 1), pour
    // qu'aucune longueur « px » ne passe sous son minimum, et les réglages avec ces longueurs mises à l'échelle
    double previewScale(const json::Value& params, double wanted) const;
    json::Value scaled(const json::Value& params, double scale) const;
    // Valeurs de l'utilisateur vérifiées : défaut pour une valeur absente, nombres ramenés dans min..max (entiers
    // arrondis), mauvais type ou choix inconnu : erreur
    std::optional<json::Value> resolve(const json::Value& params, Error* error) const;
};

bool validId(std::string_view id);
// Nom du menu : espaces et caractères invisibles retirés aux deux bouts ; 1 à 64 caractères imprimables
std::string trimName(std::string_view name);
bool printableName(std::string_view name);

class Plugin {
public:
    ~Plugin();
    Plugin(const Plugin&) = delete;
    Plugin& operator=(const Plugin&) = delete;

    // Vérifie et charge un module : en-tête, aucun import, pc_abi_version, manifeste, exportations
    static std::shared_ptr<Plugin> load(const std::vector<uint8_t>& bytes, const Limits& limits, Error* error);
    // Filtre Filter Factory : .8bf autonome (ressource PARM) ou réglages (.afs, .txt, .pff) ; fileName donne
    // l'identifiant (« ff. » et le nom du fichier sans extension), le titre d'un fichier de réglages et son format
    static std::shared_ptr<Plugin> loadFilterFactory(const std::vector<uint8_t>& bytes, const std::string& fileName, Error* error);
    bool filterFactory() const { return ff_ != nullptr; }
    // Filter Factory : sous-menu du menu Filtre (catégorie du filtre), comme dans Photoshop
    const std::string& category() const { return category_; }

    const Manifest& manifest() const { return manifest_; }
    const std::string& id() const { return manifest_.id; }
    size_t size() const { return size_; }
    size_t memoryBytes() const { return memoryBytes_; }
    const std::string& source() const { return source_; } // fichier d'origine
    void setSource(std::string path) { source_ = std::move(path); }
    const Limits& limits() const { return limits_; }

    // Applique le filtre à px (RVBA non prémultiplié, w × h, coin (x0, y0) dans le document), par bandes en
    // parallèle ; canvasW × canvasH : taille du document. Les valeurs non finies gardent l'ancienne valeur, les autres
    // sont ramenées entre 0 et 1 (sauf les couleurs en 32 bits). En cas d'erreur, px n'est pas modifié. Avec clip (dans px), seule
    // cette zone est calculée, le reste sert de contexte. cancel arrête le calcul entre deux bandes (rend faux).
    // planes (Filter Factory) : 1 pour un masque ou une couche, 3 pour un calque sans transparence (arrière-plan), 4
    // sinon ; format (WebAssembly) : celui des couches de px, entrelacées, alpha en dernier ; un masque ou une couche
    // alpha (coverage) n'en a qu'une. X × Y est la taille de px (la zone filtrée : la sélection, ou toute la zone de travail).
    bool apply(FloatImage& px, int w, int h, int x0, int y0, int canvasW, int canvasH, const json::Value& params, Error* error,
               const Rect* clip = nullptr, const std::atomic<bool>* cancel = nullptr, int planes = 4, PixelFormat format = {}) const;
    // Filter Factory, pour l'aperçu : in est toute la zone filtrée (w × h, RVBA 8 bits non prémultiplié) ; seuls les
    // pixels (ox + i·step, oy + j·step) sont calculés, dans out (ow × oh × 4), avec les coordonnées de la pleine taille
    bool applySampled(const uint8_t* in, int w, int h, int planes, const json::Value& params, int ox, int oy, int ow, int oh, int step,
                      uint8_t* out, Error* error, const std::atomic<bool>* cancel = nullptr) const;

    struct Module; // module chargé par WAMR (plugin.cpp)

private:
    Plugin() = default;
    Manifest manifest_;
    Limits limits_;
    size_t size_ = 0;
    size_t memoryBytes_ = 0; // mémoire linéaire au plus, par instance : la limite, ou moins si le module le déclare
    std::string source_;
    std::unique_ptr<Module> module_;
    std::shared_ptr<const ff::Program> ff_; // filtre Filter Factory (sans module WebAssembly)
    std::array<int, 8> ffValues_{};         // ses curseurs, pour ceux que la boîte ne montre pas
    std::string category_;
    std::optional<std::array<int, 8>> ffControls(const json::Value& params, Error* error) const;
};

// Les modules installés, pour tout le processus (comme Photoshop) : triés par identifiant ; un module de même
// identifiant remplace l'ancien.
namespace registry {
std::shared_ptr<Plugin> install(std::shared_ptr<Plugin> plugin);
std::shared_ptr<Plugin> get(const std::string& id);
std::vector<std::shared_ptr<Plugin>> list();
bool remove(const std::string& id);
uint64_t revision(); // change à chaque installation ou retrait
void clear();
// Lit un fichier .wasm, ou un filtre Filter Factory (.8bf, .afs, .txt, .pff), et le charge
std::shared_ptr<Plugin> loadFile(const std::string& path, const Limits& limits, Error* error);
bool filterFactoryFile(const std::string& path); // d'après l'extension
struct FolderReport {
    std::vector<std::string> loaded;                          // identifiants installés
    std::vector<std::pair<std::string, std::string>> failed; // (fichier, erreur)
};
// Installe tous les *.wasm du dossier (pas les sous-dossiers), les .8bf, .afs, .pff et les .txt de Filter Factory,
// dans l'ordre des noms ; un mauvais module est signalé et sauté
FolderReport loadFolder(const std::string& dir);
} // namespace registry

} // namespace img::plugin
