// Filtres Filter Factory : le langage de formules du module Filter Factory de Photoshop (r, g, b, a, x, y, ctl(n),
// src(x, y, z)…), et la lecture des filtres qu'il produit. Un .8bf « autonome » de Filter Factory garde ses formules
// en clair dans une ressource PARM : elle est cherchée dans le fichier, sans jamais exécuter son code (comme
// FilterFoundry). Les fichiers de réglages .afs (et .txt, .pff de Premiere) donnent directement les formules.
//
// Les fonctions suivent Filter Factory 3.0.4 pour Windows (tables et arrondis relevés par FilterFoundry) ; les noms
// ajoutés par FilterFoundry (rmax, pow, sqrt, src0…) sont aussi compris.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace img::ff {

constexpr int kMaxFormula = 1023; // caractères d'une formule (Filter Factory : 1024 avec le zéro final)

// Un filtre : la ressource PARM d'un .8bf (Photoshop ou Premiere, Windows ou Mac OS) ou un fichier de réglages
struct Parm {
    std::string category, title, copyright, author; // UTF-8
    std::array<int, 8> val{};                        // valeurs des curseurs (0 à 255)
    bool popDialog = true;                           // boîte de réglages avant l'application
    std::array<bool, 4> mapUsed{};
    std::array<bool, 8> ctlUsed{};
    std::array<std::string, 4> mapLabel;
    std::array<std::string, 8> ctlLabel;
    std::array<std::string, 4> formula; // rouge, vert, bleu, alpha
    bool settings = false;              // fichier de réglages : ni titre ni libellés, curseurs déduits des formules
};

// .8bf : la première ressource PARM trouvée ; sinon nullopt et la raison dans *error
std::optional<Parm> readPlugin(const std::vector<uint8_t>& bytes, std::string* error);
// .afs, .txt (« %RGB-1.0 », 8 valeurs, 4 formules séparées par une ligne vide) ; premiere : ordre B, V, R, A (.pff)
std::optional<Parm> readSettings(const std::vector<uint8_t>& bytes, bool premiere, std::string* error);
bool looksLikeSettings(const std::vector<uint8_t>& bytes); // commence par « %RGB-1.0 »

class Program {
public:
    // Les quatre formules (rouge, vert, bleu, alpha) ; une erreur nomme la couche, la position et la cause
    static std::shared_ptr<const Program> compile(const std::array<std::string, 4>& formulas, std::string* error);
    ~Program();

    // Curseurs lus par les formules (ctl, val et map avec un numéro constant ; un numéro calculé les lit tous)
    const std::array<bool, 8>& ctlUsed() const { return ctlUsed_; }
    const std::array<bool, 4>& mapUsed() const { return mapUsed_; }
    // rnd, rst ou put : le résultat dépend de l'ordre des pixels, qui sont alors calculés un par un, dans l'ordre
    bool stateful() const { return stateful_; }

    // in : la zone filtrée (X × Y = w × h), RVBA 8 bits non prémultiplié ; planes : 1 (gris dans le rouge), 3 (sans
    // transparence : alpha inchangé) ou 4. Calcule les pixels (ox + i·step, oy + j·step), i < ow, j < oh, dans out
    // (ow × oh × 4), ramenés dans la zone. Rend faux si cancel l'arrête.
    bool run(const uint8_t* in, int w, int h, int planes, const std::array<int, 8>& ctl, int ox, int oy, int ow, int oh, int step,
             uint8_t* out, const std::atomic<bool>* cancel = nullptr) const;

    struct Code; // arbre compilé (filterfactory.cpp)

private:
    Program() = default;
    std::unique_ptr<Code> code_;
    std::array<bool, 8> ctlUsed_{};
    std::array<bool, 4> mapUsed_{};
    bool stateful_ = false;
};

} // namespace img::ff
