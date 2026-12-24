// Ce que les opérateurs graphiques de PostScript se partagent (en-tête privé de core/postscript*.cpp)
#pragma once

#include "postscriptpdf.h"
#include "postscriptvm.h"

namespace img::ps {

inline constexpr const char* kPatternMatrix = "ImaginePatternMatrix"; // l'espace du motif, gardé dans son dictionnaire

// Les nombres d'un tableau ; vide si ce n'en est pas un
std::vector<double> numbers(const Obj& a);
std::array<double, 4> numbers4(const Obj& a); // rangecheck s'il n'y en a pas quatre
std::optional<double> numberOf(Interp& ip, const Dict* d, std::string_view key);
uint8_t to8(double v); // 0..1 vers 0..255

// Tracés
SegPath rectPath(const M& ctm, double x, double y, double w, double h);
void clipTo(Interp& ip, SegPath path, bool eo);
void newPath(Interp& ip);
void fillPath(Interp& ip, const SegPath& path, bool eo);
void strokePath(Interp& ip, const SegPath& path);
void fillCurrent(Interp& ip, bool eo);
void strokeCurrent(Interp& ip);
bool fillPattern(Interp& ip, const SegPath& path, bool eo); // faux : la couleur courante n'est pas un motif

// Couleurs
SpacePtr parseSpace(Interp& ip, const Obj& o, int depth = 0);
DevColor toDevice(Interp& ip, const Space& space, const std::vector<double>& comps, int depth = 0);
Paint currentPaint(Interp& ip);
// Des couleurs sur 8 bits dans un seul espace : CMJN ou gris quand toutes le sont, RVB sinon ; rend le nombre de couches
int packColors(const std::vector<DevColor>& colors, std::string& out);

} // namespace img::ps
