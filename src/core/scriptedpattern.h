// Motifs à script : Edition › Remplir › Motif avec « Script » coché pose le motif en carreaux séparés au lieu de le
// répéter (PhotoCraft, compose/src/scripted_pattern.rs, #17428 à #17433). Six scripts ; chacun a ses réglages. Chaque
// carreau peut dériver un peu en couleur et en luminosité ; là où aucun ne passe, le résultat reste transparent.
#pragma once

#include "path.h"
#include "pattern.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace img {

enum class PatternScript : uint8_t { BrickFill, CrossWeave, PlaceAlongPath, RandomFill, Spiral, SymmetryFill }; // ordre de la liste
inline constexpr int kPatternScripts = 6;
inline constexpr int kSymmetryTypes = 33;

// Un réglage de la boîte d'un script : sa clé, sa valeur d'usine et ses bornes ; toggle : une case, 0 ou 1
struct ScriptControl {
    std::string_view key;
    double value, min, max;
    int decimals = 0;
    bool toggle = false;
    double clamp(double v) const; // la valeur d'usine si v n'est pas un nombre
};
// Dans l'ordre de la boîte, pour un motif de width × height pixels (les bornes de l'espacement en dépendent)
std::vector<ScriptControl> scriptControls(PatternScript script, int width, int height);
// Le réglage qui, coché, grise key (vide : aucun)
std::string_view scriptGreyedBy(PatternScript script, std::string_view key);
// Un tracé aplati que suit un script
struct ScriptLine {
    std::vector<PathPoint> points;
    bool closed = false;
};
std::vector<ScriptLine> scriptLines(const Path& path);

struct ScriptedPattern {
    PatternScript script = PatternScript::BrickFill;
    std::map<std::string, double, std::less<>> values; // par clé, ramenées dans leurs bornes ; absente : celle d'usine
    uint64_t seed = 1;                                 // la même graine rend les mêmes carreaux
    std::optional<std::vector<ScriptLine>> path;       // Placer le long du tracé, et Remplissage aléatoire près d'un tracé
    bool usesPath() const { return script == PatternScript::PlaceAlongPath || script == PatternScript::RandomFill; }
};

inline constexpr size_t kMaxPathTiles = 100'000; // au plus, le long d'un tracé, à portée de la zone peinte

// Les carreaux posés sur rect, ligne par ligne : alpha droit, dans les couleurs de patternColors(…, c). canvas : la zone
// de travail ; (cx, cy) : le centre d'une symétrie. Vide si le tracé demande plus de kMaxPathTiles carreaux.
std::optional<std::vector<std::array<float, 4>>> renderScripted(const ScriptedPattern& fill, const Pattern& pattern, const DocumentColor* c, Rect rect, Rect canvas,
                                                                double cx, double cy);
// Comme fillPattern : canvas ou, avec une sélection, son cadre. tooMany : rien n'est peint, le tracé demande trop de carreaux.
// area : la zone peinte sans sélection, si ce n'est pas canvas
Rect fillScripted(Plane& layer, Rect canvas, const Pattern& pattern, const ScriptedPattern& script, const Mask& selection, const FillOptions& options, bool gray,
                  bool* tooMany = nullptr, std::optional<Rect> area = {});

} // namespace img
