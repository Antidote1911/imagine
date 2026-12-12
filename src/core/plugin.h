// Modules externes WebAssembly : l'interface de PhotoCraft (ABI v1, ../photocraft/docs/plugins.md), pour qu'un
// même fichier .wasm marche dans les deux logiciels.
//
// Un module est exécuté par WAMR (interpréteur) dans un bac à sable : aucun import (ni WASI, ni fichiers, ni
// réseau, ni horloge), budget d'instructions, mémoire plafonnée, pile limitée, instance neuve par bande. Toute
// erreur (module mal formé, piège, budget épuisé, manifeste invalide, code d'erreur) devient une Error ; le
// document n'est alors pas modifié.
#pragma once

#include "filter.h"
#include "json.h"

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
};

struct Manifest {
    std::string id, name, version, author, description;
    std::vector<ParamSpec> params; // dans l'ordre de la boîte
    int overlap = 0;
    bool layerCopy = false; // extension Imagine : conserver le calque source
    bool canvasArea = false; // area: "canvas" (sinon "content")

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

    const Manifest& manifest() const { return manifest_; }
    const std::string& id() const { return manifest_.id; }
    size_t size() const { return size_; }
    size_t memoryBytes() const { return memoryBytes_; }
    const std::string& source() const { return source_; } // fichier d'origine
    void setSource(std::string path) { source_ = std::move(path); }
    const Limits& limits() const { return limits_; }

    // Applique le filtre à px (RVBA non prémultiplié, w × h, coin (x0, y0) dans le document), par bandes en
    // parallèle ; canvasW × canvasH : taille du document. Les valeurs non finies gardent l'ancienne valeur, tout
    // est ramené entre 0 et 1 (document 8 bits). En cas d'erreur, px n'est pas modifié. Avec clip (dans px), seule
    // cette zone est calculée, le reste sert de contexte. cancel arrête le calcul entre deux bandes (rend faux).
    bool apply(FloatImage& px, int w, int h, int x0, int y0, int canvasW, int canvasH, const json::Value& params, Error* error,
               const Rect* clip = nullptr, const std::atomic<bool>* cancel = nullptr) const;

    struct Module; // module chargé par WAMR (plugin.cpp)

private:
    Plugin() = default;
    Manifest manifest_;
    Limits limits_;
    size_t size_ = 0;
    size_t memoryBytes_ = 0; // mémoire linéaire au plus, par instance : la limite, ou moins si le module le déclare
    std::string source_;
    std::unique_ptr<Module> module_;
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
// Lit un fichier .wasm (un fichier ordinaire, sous la taille limite) et le charge
std::shared_ptr<Plugin> loadFile(const std::string& path, const Limits& limits, Error* error);
struct FolderReport {
    std::vector<std::string> loaded;                          // identifiants installés
    std::vector<std::pair<std::string, std::string>> failed; // (fichier, erreur)
};
// Installe tous les *.wasm du dossier (pas les sous-dossiers), dans l'ordre des noms ; un mauvais module est
// signalé et sauté
FolderReport loadFolder(const std::string& dir);
} // namespace registry

} // namespace img::plugin
