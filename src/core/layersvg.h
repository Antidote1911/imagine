// Calque › Copier le SVG : le calque choisi en SVG, sous la forme qu'écrit Photoshop (règles de PhotoCraft,
// crates/engine-vector/src/cmd/layer_svg_cmds.rs). Les coordonnées partent du coin de ce que montre le calque. Une forme
// est un <path> (pair-impair, depuis son point le plus haut, dans le sens horaire), un texte un <text>, un calque de
// pixels une <image> vide, un groupe ses enfants visibles du bas vers le haut (les objets dynamiques n'y écrivent
// rien) ; une ombre portée est un <filter> autour de l'élément. Même disponibilité que Copier CSS (canCopyCss).
#pragma once

#include <functional>
#include <string>
#include <vector>

namespace img {

class Document;
struct TextContent;
struct Path;

// Une ligne de texte mise en page par l'interface : son texte et le début de sa ligne de base, dans le document
struct SvgTextLine {
    std::string text;
    double x = 0, y = 0;
};
using SvgTextLayout = std::function<std::vector<SvgTextLine>(const TextContent&)>;

// Le SVG du calque choisi, vide si la commande n'est pas possible. defaultFamily : la police d'un texte sans famille.
std::string layerSvg(const Document& doc, const std::string& defaultFamily, const SvgTextLayout& layout = {}, std::vector<std::string>* omitted = nullptr);

// Attribut d d’un tracé SVG, exprimé depuis le coin supérieur gauche (ox, oy).
std::string svgPathData(const Path& path, double ox, double oy);

// Formats de Photoshop, exposés pour les tests
std::string svgNumber(double v);      // toujours trois décimales, jamais « -0.000 »
std::string svgOpacity(double v);     // une opacité (0 à 1) en valeur de 8 bits sur 255

} // namespace img
